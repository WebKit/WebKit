set(MACOSX_FRAMEWORK_IDENTIFIER com.apple.WebCore)
if (WebCore_INSTALL_NAME_DIR)
    set_target_properties(WebCore PROPERTIES
        INSTALL_NAME_DIR "${WebCore_INSTALL_NAME_DIR}"
    )
endif ()

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/WebCore/Modules")
configure_file(${WEBCORE_DIR}/WebCore.modulemap ${CMAKE_BINARY_DIR}/WebCore/Modules/module.modulemap COPYONLY)

target_compile_options(WebCore PRIVATE
    "$<$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/WebCorePrefix.h>")

target_compile_options(WebCore PRIVATE ${WEBKIT_PRIVATE_FRAMEWORKS_COMPILE_FLAG})

if (NOT WEBKIT_SDK_IS_MACCATALYST)
    target_link_options(WebCore PRIVATE "LINKER:-weak_framework,BrowserEngineKit")
endif ()

target_link_options(WebCore PRIVATE
    "LINKER:-unexported_symbols_list,${WEBCORE_DIR}/Configurations/WebCore.unexp"
)

find_library(ACCELERATE_LIBRARY Accelerate)
find_library(AUDIOTOOLBOX_LIBRARY AudioToolbox)
find_library(AVFOUNDATION_LIBRARY AVFoundation)
find_library(CFNETWORK_LIBRARY CFNetwork)
find_library(COMPRESSION_LIBRARY Compression)
find_library(COREAUDIO_LIBRARY CoreAudio)
find_library(COREMEDIA_LIBRARY CoreMedia)
find_library(FONTPARSER_LIBRARY FontParser HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks/FontServices.framework)
find_library(IOKIT_LIBRARY IOKit)
find_library(IOSURFACE_LIBRARY IOSurface)
find_library(LIBACCESSIBILITY_LIBRARY Accessibility PATHS ${CMAKE_OSX_SYSROOT}/usr/lib NO_CMAKE_FIND_ROOT_PATH NO_DEFAULT_PATH)
if (NOT WEBKIT_SDK_IS_MACCATALYST)
    find_library(ACCESSIBILITYSUPPORT_LIBRARY AccessibilitySupport HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks)
endif ()
find_library(METAL_LIBRARY Metal)
find_library(NETWORKEXTENSION_LIBRARY NetworkExtension)
find_library(QUARTZCORE_LIBRARY QuartzCore)
find_library(SECURITY_LIBRARY Security)
find_library(SYSTEMCONFIGURATION_LIBRARY SystemConfiguration)
find_library(UNIFORMTYPEIDENTIFIERS_LIBRARY UniformTypeIdentifiers)
find_library(VIDEOTOOLBOX_LIBRARY VideoToolbox)
find_library(XML2_LIBRARY XML2)
find_library(APPLICATIONSERVICES_LIBRARY ApplicationServices)
find_library(AUDIOUNIT_LIBRARY AudioUnit)
find_library(CARBON_LIBRARY Carbon)
find_library(COCOA_LIBRARY Cocoa)
find_library(CORESERVICES_LIBRARY CoreServices)
find_library(DISKARBITRATION_LIBRARY DiskArbitration)
find_library(OPENGL_LIBRARY OpenGL)
find_library(QUARTZ_LIBRARY Quartz)
find_library(LOOKUP_FRAMEWORK Lookup HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks)
find_library(APPSUPPORT_LIBRARY AppSupport HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks)
if (NOT WEBKIT_SDK_IS_MACCATALYST)
    find_library(IOSURFACEACCELERATOR_LIBRARY IOSurfaceAccelerator HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks)
endif ()
find_library(IMAGEIO_LIBRARY ImageIO)
find_library(CORETEXT_LIBRARY CoreText)
find_library(COREIMAGE_LIBRARY CoreImage)
find_library(COREVIDEO_LIBRARY CoreVideo)
find_library(GRAPHICSSERVICES_LIBRARY GraphicsServices HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks)
find_library(MOBILEGESTALT_LIBRARY MobileGestalt HINTS ${CMAKE_OSX_SYSROOT}/usr/lib)
find_library(MOBILECORESERVICES_LIBRARY MobileCoreServices)
find_library(UIKIT_LIBRARY UIKit)

# SQLite3::SQLite3 and ZLIB::ZLIB are declared in OptionsCocoa.cmake; only search
# if missing (e.g. ANGLE/WebCore configured standalone).
if (NOT TARGET SQLite3::SQLite3)
    find_package(SQLite3 REQUIRED)
    add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
endif ()
if (NOT TARGET ZLIB::ZLIB)
    find_package(ZLIB REQUIRED)
endif ()

list(APPEND WebCore_UNIFIED_SOURCE_LIST_FILES
    "SourcesCocoa.txt"
)
# FIXME: Test building on iOS and then enable on iOS.
if (WEBKIT_SDK_IS_MACOS)
    list(APPEND WebCore_UNIFIED_SOURCE_LIST_FILES
        "SourcesCMakeCocoa.txt"
    )
endif ()
if (USE_APPLE_INTERNAL_SDK)
    list(APPEND WebCore_UNIFIED_SOURCE_LIST_FILES
        "SourcesCocoaInternalSDK.txt"
    )
endif ()

list(APPEND WebCore_LIBRARIES
    ${ACCELERATE_LIBRARY}
    ${AUDIOTOOLBOX_LIBRARY}
    ${AVFOUNDATION_LIBRARY}
    ${CFNETWORK_LIBRARY}
    ${COMPRESSION_LIBRARY}
    ${COREAUDIO_LIBRARY}
    ${COREMEDIA_LIBRARY}
    ${FONTPARSER_LIBRARY}
    ${IOKIT_LIBRARY}
    ${IOSURFACE_LIBRARY}
    ${LIBACCESSIBILITY_LIBRARY}
    ${METAL_LIBRARY}
    ${NETWORKEXTENSION_LIBRARY}
    ${QUARTZCORE_LIBRARY}
    ${SECURITY_LIBRARY}
    ${SQLITE3_LIBRARIES}
    ${SYSTEMCONFIGURATION_LIBRARY}
    ${UNIFORMTYPEIDENTIFIERS_LIBRARY}
    ${VIDEOTOOLBOX_LIBRARY}
    ${XML2_LIBRARY}
)

if (WEBKIT_PLATFORM_MAC)
    list(APPEND WebCore_LIBRARIES
        ${AUDIOUNIT_LIBRARY}
        ${CARBON_LIBRARY}
        ${COCOA_LIBRARY}
        ${CORESERVICES_LIBRARY}
        ${DISKARBITRATION_LIBRARY}
        ${OPENGL_LIBRARY}
        ${QUARTZ_LIBRARY}
        $<$<BOOL:${LOOKUP_FRAMEWORK}>:${LOOKUP_FRAMEWORK}>
    )
endif ()

if (WEBKIT_SDK_IS_IOS_FAMILY)
    list(APPEND WebCore_LIBRARIES
        ${COREIMAGE_LIBRARY}
        ${CORETEXT_LIBRARY}
        ${COREVIDEO_LIBRARY}
        ${IMAGEIO_LIBRARY}
        ${MOBILECORESERVICES_LIBRARY}
        ${UIKIT_LIBRARY}
        $<$<BOOL:${APPSUPPORT_LIBRARY}>:${APPSUPPORT_LIBRARY}>
        $<$<BOOL:${GRAPHICSSERVICES_LIBRARY}>:${GRAPHICSSERVICES_LIBRARY}>
        $<$<BOOL:${MOBILEGESTALT_LIBRARY}>:${MOBILEGESTALT_LIBRARY}>
        $<$<BOOL:${IOSURFACEACCELERATOR_LIBRARY}>:${IOSURFACEACCELERATOR_LIBRARY}>
    )
endif ()

if (WEBKIT_SDK_IS_MACCATALYST)
    find_library(APPKIT_LIBRARY AppKit)
    list(APPEND WebCore_LIBRARIES ${APPKIT_LIBRARY})
endif ()

if (USE_APPLE_INTERNAL_SDK AND (CMAKE_BUILD_TYPE STREQUAL "Debug"))
    # FIXME: WebCore's precompiled header, when built with -fpch-codegen,
    # compiles an inline function from CoreGraphics which references a symbol
    # from libCrashReporterClient. Work around by linking aginst the library,
    # but really, it's hazardous for WebCore to generate code from other system
    # libraries, and we should find away to keep these out of the prefix.
    # Debug-only because the code is dead-stripped in Release.
    list(APPEND WebCore_LIBRARIES -lCrashReporterClient)
endif ()

if (ACCESSIBILITYSUPPORT_LIBRARY)
    list(APPEND WebCore_LIBRARIES ${ACCESSIBILITYSUPPORT_LIBRARY})
endif ()

if (NOT USE_LIBWEBRTC)
    set(_webm_parser_dir "${CMAKE_SOURCE_DIR}/Source/ThirdParty/libwebrtc/Source/third_party/libwebm/webm_parser")
    set(_webm_parser_srcs
        "${_webm_parser_dir}/src/ancestory.cc"
        "${_webm_parser_dir}/src/bit_utils.cc"
        "${_webm_parser_dir}/src/block_header_parser.cc"
        "${_webm_parser_dir}/src/block_parser.cc"
        "${_webm_parser_dir}/src/buffer_reader.cc"
        "${_webm_parser_dir}/src/callback.cc"
        "${_webm_parser_dir}/src/date_parser.cc"
        "${_webm_parser_dir}/src/file_reader.cc"
        "${_webm_parser_dir}/src/float_parser.cc"
        "${_webm_parser_dir}/src/id_element_parser.cc"
        "${_webm_parser_dir}/src/id_parser.cc"
        "${_webm_parser_dir}/src/istream_reader.cc"
        "${_webm_parser_dir}/src/master_parser.cc"
        "${_webm_parser_dir}/src/parser_utils.cc"
        "${_webm_parser_dir}/src/segment_parser.cc"
        "${_webm_parser_dir}/src/size_parser.cc"
        "${_webm_parser_dir}/src/skip_parser.cc"
        "${_webm_parser_dir}/src/unknown_parser.cc"
        "${_webm_parser_dir}/src/var_int_parser.cc"
        "${_webm_parser_dir}/src/virtual_block_parser.cc"
        "${_webm_parser_dir}/src/void_parser.cc"
        "${_webm_parser_dir}/src/webm_parser.cc"
    )
    add_library(WebMParser OBJECT ${_webm_parser_srcs})
    target_include_directories(WebMParser PRIVATE "${_webm_parser_dir}/include" "${_webm_parser_dir}")
    target_compile_definitions(WebMParser PRIVATE WEBRTC_WEBKIT_BUILD)
    target_compile_options(WebMParser PRIVATE -w)
    list(APPEND WebCore_PRIVATE_LIBRARIES WebMParser)
    unset(_webm_parser_dir)
    unset(_webm_parser_srcs)
endif ()

if (ENABLE_AV1)
    list(APPEND WebCore_PRIVATE_LIBRARIES dav1d)
endif ()

if (ENABLE_WEBGPU)
    list(APPEND WebCore_FRAMEWORKS WebGPU)
endif ()

set(WebCore_EXTRA_LINK_OPTIONS "LINKER:-force_load,$<TARGET_FILE:PAL>")

find_library(COREUI_FRAMEWORK CoreUI HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks)
if (COREUI_FRAMEWORK)
    list(APPEND WebCore_LIBRARIES ${COREUI_FRAMEWORK})
endif ()

find_library(DATADETECTORSCORE_FRAMEWORK DataDetectorsCore HINTS ${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks)
if (DATADETECTORSCORE_FRAMEWORK)
    list(APPEND WebCore_LIBRARIES ${DATADETECTORSCORE_FRAMEWORK})
endif ()

set(_libwebrtc_fwd "${CMAKE_BINARY_DIR}/libwebrtc-forwarding")
file(MAKE_DIRECTORY "${_libwebrtc_fwd}/libwebrtc")
foreach (_h opus_defines.h opus_types.h)
    if (NOT EXISTS "${_libwebrtc_fwd}/libwebrtc/${_h}")
        file(CREATE_LINK
            "${CMAKE_SOURCE_DIR}/Source/ThirdParty/libwebrtc/Source/third_party/opus/src/include/${_h}"
            "${_libwebrtc_fwd}/libwebrtc/${_h}"
            SYMBOLIC)
    endif ()
endforeach ()
if (NOT EXISTS "${_libwebrtc_fwd}/webm")
    file(CREATE_LINK
        "${CMAKE_SOURCE_DIR}/Source/ThirdParty/libwebrtc/Source/third_party/libwebm"
        "${_libwebrtc_fwd}/webm"
        SYMBOLIC)
endif ()
unset(_libwebrtc_fwd)
unset(_h)

list(APPEND WebCore_PRIVATE_DEFINITIONS WEBRTC_WEBKIT_BUILD)

list(APPEND WebCore_PRIVATE_DEFINITIONS
    WEBCORE_VERSION_MAJOR=${WEBKIT_MAC_VERSION_MAJOR}
    WEBCORE_VERSION_MINOR=${WEBKIT_MAC_VERSION_MINOR}
    WEBCORE_VERSION_TINY=${WEBKIT_MAC_VERSION_TINY}
)

list(APPEND WebCore_PRIVATE_INCLUDE_DIRECTORIES
    "${CMAKE_SOURCE_DIR}/Source/WebCore/accessibility/cocoa"
    "${CMAKE_SOURCE_DIR}/Source/WebCore/Modules/ShapeDetection/Implementation/Cocoa"
    "${CMAKE_SOURCE_DIR}/Source/WebCore/Modules/speech/cocoa"
    "${CMAKE_SOURCE_DIR}/Source/WebCore/platform/video-codecs/cocoa"
    "${CMAKE_SOURCE_DIR}/Source/WebCore/platform/xr/cocoa"
    "${CMAKE_SOURCE_DIR}/Source/WebCore/platform/mediastream"
    "${CMAKE_SOURCE_DIR}/Source/WebCore/platform/mediastream/cocoa"
    "${CMAKE_BINARY_DIR}/libwebrtc/PrivateHeaders"
    "${CMAKE_SOURCE_DIR}/Source/ThirdParty/libwebrtc/Source"
    "${CMAKE_SOURCE_DIR}/Source/ThirdParty/libwebrtc/Source/third_party/libwebm/webm_parser/include"
    "${CMAKE_SOURCE_DIR}/Source/ThirdParty/libwebrtc/Source/third_party/libwebm"
    "${CMAKE_BINARY_DIR}/libwebrtc-forwarding"
    "${WEBCORE_DIR}/Modules/applepay-ams-ui"
    "${WEBCORE_DIR}/Modules/webauthn/apdu"
    "${WEBCORE_DIR}/bridge/objc"
    "${WEBCORE_DIR}/crypto/cocoa"
    "${WEBCORE_DIR}/crypto/mac"
    "${WEBCORE_DIR}/editing/cocoa"
    "${WEBCORE_DIR}/html/shadow/cocoa"
    "${WEBCORE_DIR}/layout/tableformatting"
    "${WEBCORE_DIR}/loader/archive/cf"
    "${WEBCORE_DIR}/loader/cf"
    "${WEBCORE_DIR}/loader/cocoa"
    "${WEBCORE_DIR}/loader/images/pdf"
    "${WEBCORE_DIR}/page/cocoa"
    "${WEBCORE_DIR}/page/scrolling/cocoa"
    "${WEBCORE_DIR}/page/writing-tools"
    "${WEBCORE_DIR}/platform/audio/cocoa"
    "${WEBCORE_DIR}/platform/cf"
    "${WEBCORE_DIR}/platform/cocoa"
    "${WEBCORE_DIR}/platform/gamepad/cocoa"
    "${WEBCORE_DIR}/platform/graphics/angle"
    "${WEBCORE_DIR}/platform/graphics/avfoundation"
    "${WEBCORE_DIR}/platform/graphics/avfoundation/cf"
    "${WEBCORE_DIR}/platform/graphics/avfoundation/objc"
    "${WEBCORE_DIR}/platform/graphics/ca"
    "${WEBCORE_DIR}/platform/graphics/ca/cocoa"
    "${WEBCORE_DIR}/platform/graphics/cocoa"
    "${WEBCORE_DIR}/platform/graphics/cocoa/controls"
    "${WEBCORE_DIR}/platform/graphics/coreimage"
    "${WEBCORE_DIR}/platform/graphics/coretext"
    "${WEBCORE_DIR}/platform/graphics/cg"
    "${WEBCORE_DIR}/platform/graphics/cv"
    "${WEBCORE_DIR}/platform/graphics/gpu"
    "${WEBCORE_DIR}/platform/graphics/gpu/cocoa"
    "${WEBCORE_DIR}/platform/graphics/gpu/legacy"
    "${WEBCORE_DIR}/platform/graphics/egl"
    "${WEBCORE_DIR}/platform/graphics/opentype"
    "${WEBCORE_DIR}/platform/graphics/opengl"
    "${WEBCORE_DIR}/platform/graphics/re"
    "${WEBCORE_DIR}/platform/image-decoders"
    "${WEBCORE_DIR}/platform/mediacapabilities"
    "${WEBCORE_DIR}/platform/mediarecorder/cocoa"
    "${WEBCORE_DIR}/platform/mediastream/cocoa"
    "${WEBCORE_DIR}/platform/mediastream/libwebrtc"
    "${WEBCORE_DIR}/platform/network/cocoa"
    "${WEBCORE_DIR}/platform/network/cf"
    "${WEBCORE_DIR}/platform/text/cf"
    "${WEBCORE_DIR}/platform/text/cocoa"
    "${WEBCORE_DIR}/platform/spi/cf"
    "${WEBCORE_DIR}/platform/spi/cg"
    "${WEBCORE_DIR}/platform/spi/cocoa"
    "${WEBCORE_DIR}/platform/video-codecs"
    "${WEBCORE_DIR}/rendering/cocoa"

    "${WEBCORE_DIR}/accessibility/ios"
    "${WEBCORE_DIR}/accessibility/isolatedtree/mac"
    "${WEBCORE_DIR}/accessibility/mac"
    "${WEBCORE_DIR}/dom/mac"
    "${WEBCORE_DIR}/editing/ios"
    "${WEBCORE_DIR}/editing/mac"
    "${WEBCORE_DIR}/loader/ios"
    "${WEBCORE_DIR}/Modules/system-preview"
    "${WEBCORE_DIR}/page/ios"
    "${WEBCORE_DIR}/page/mac"
    "${WEBCORE_DIR}/page/scrolling/mac"
    "${WEBCORE_DIR}/platform/audio/ios"
    "${WEBCORE_DIR}/platform/audio/mac"
    "${WEBCORE_DIR}/platform/graphics/ios"
    "${WEBCORE_DIR}/platform/graphics/ios/controls"
    "${WEBCORE_DIR}/platform/graphics/mac"
    "${WEBCORE_DIR}/platform/graphics/mac/controls"
    "${WEBCORE_DIR}/platform/ios"
    "${WEBCORE_DIR}/platform/ios/wak"
    "${WEBCORE_DIR}/platform/mac"
    "${WEBCORE_DIR}/platform/mediastream/ios"
    "${WEBCORE_DIR}/platform/mediastream/mac"
    "${WEBCORE_DIR}/platform/network/ios"
    "${WEBCORE_DIR}/platform/network/mac"
    "${WEBCORE_DIR}/platform/spi/mac"
    "${WEBCORE_DIR}/platform/text/mac"
    "${WEBCORE_DIR}/plugins/mac"
    "${WEBCORE_DIR}/rendering/ios"

    "${WebCore_PRIVATE_FRAMEWORK_HEADERS_DIR}"
)

list(APPEND WebCore_SOURCES
    Modules/geolocation/cocoa/GeolocationPositionDataCocoa.mm

    Modules/paymentrequest/MerchantValidationEvent.cpp

    Modules/webaudio/MediaStreamAudioSourceCocoa.cpp

    Modules/webauthn/AuthenticationExtensionsClientInputs.cpp
    Modules/webauthn/AuthenticationExtensionsClientOutputs.cpp

    dom/SlotAssignment.cpp

    editing/TextListParser.cpp

    editing/cocoa/AlternativeTextUIController.mm
    editing/cocoa/AutofillElements.cpp
    editing/cocoa/TextAlternativeWithRange.mm

    editing/mac/UniversalAccessZoom.mm

    html/HTMLSlotElement.cpp

    html/shadow/SpatialImageControls.cpp

    loader/cocoa/PrivateClickMeasurementCocoa.mm

    loader/images/pdf/PDFDocumentImage.cpp

    page/ViewportConfiguration.cpp

    platform/CPUMonitor.cpp
    platform/DictationCaretAnimator.cpp
    platform/LocalizedStrings.cpp
    platform/OpacityCaretAnimator.cpp
    platform/ScrollableArea.cpp

    platform/audio/AudioSession.cpp

    platform/audio/cocoa/AudioBusCocoa.mm
    platform/audio/cocoa/AudioDecoderCocoa.cpp
    platform/audio/cocoa/AudioEncoderCocoa.cpp
    platform/audio/cocoa/AudioSessionCocoa.mm
    platform/audio/cocoa/FFTFrameCocoa.cpp
    platform/audio/cocoa/WebAudioBufferList.cpp

    platform/cf/KeyedDecoderCF.cpp
    platform/cf/KeyedEncoderCF.cpp
    platform/cf/MainThreadSharedTimerCF.cpp
    platform/cf/MediaAccessibilitySoftLink.cpp
    platform/cf/SharedBufferCF.cpp

    platform/cocoa/ContentFilterUnblockHandlerCocoa.mm
    platform/cocoa/CoreVideoSoftLink.cpp
    platform/cocoa/FileMonitorCocoa.mm
    platform/cocoa/KeyEventCocoa.mm
    platform/cocoa/LocalizedStringsCocoa.mm
    platform/cocoa/LoggingCocoa.mm
    platform/cocoa/MIMETypeRegistryCocoa.mm
    platform/cocoa/MediaPlayerSoftLink.mm
    platform/cocoa/MediaRemoteSoftLink.mm
    platform/cocoa/NetworkExtensionContentFilter.mm
    platform/cocoa/ParentalControlsContentFilter.mm
    platform/cocoa/PasteboardCocoa.mm
    platform/cocoa/SearchPopupMenuCocoa.mm
    platform/cocoa/SerializedPlatformDataCueCocoa.mm
    platform/cocoa/SharedBufferCocoa.mm
    platform/cocoa/SharedMemoryCocoa.mm
    platform/cocoa/SharedVideoFrameInfo.mm
    platform/cocoa/StringUtilities.mm
    platform/cocoa/SystemBattery.mm
    platform/cocoa/SystemVersion.mm
    platform/cocoa/TelephoneNumberDetectorCocoa.cpp
    platform/cocoa/ThemeCocoa.mm
    platform/cocoa/VideoFullscreenCaptions.mm
    platform/cocoa/VideoToolboxSoftLink.cpp
    platform/cocoa/WebAVPlayerLayer.mm
    platform/cocoa/WebCoreNSErrorExtras.mm
    platform/cocoa/WebCoreNSURLExtras.mm
    platform/cocoa/WebCoreObjCExtras.mm
    platform/cocoa/WebNSAttributedStringExtras.mm

    platform/gamepad/cocoa/CoreHapticsSoftLink.mm
    platform/gamepad/cocoa/GameControllerHapticEffect.mm
    platform/gamepad/cocoa/GameControllerHapticEngines.mm
    platform/gamepad/cocoa/GameControllerSoftLink.mm

    platform/graphics/DisplayRefreshMonitor.cpp
    platform/graphics/DisplayRefreshMonitorManager.cpp
    platform/graphics/FourCC.cpp

    platform/graphics/avfoundation/AVTrackPrivateAVFObjCImpl.mm
    platform/graphics/avfoundation/AudioSourceProviderAVFObjC.mm
    platform/graphics/avfoundation/CDMFairPlayStreaming.cpp
    platform/graphics/avfoundation/InbandMetadataTextTrackPrivateAVF.cpp
    platform/graphics/avfoundation/InbandTextTrackPrivateAVF.cpp
    platform/graphics/avfoundation/LegacyCDMPrivateAVFObjC.mm
    platform/graphics/avfoundation/MediaPlaybackTargetCocoa.mm
    platform/graphics/avfoundation/MediaPlayerPrivateAVFoundation.cpp
    platform/graphics/avfoundation/MediaSelectionGroupAVFObjC.mm
    platform/graphics/avfoundation/WebAVSampleBufferListener.mm

    platform/graphics/avfoundation/objc/AVAssetTrackUtilities.mm
    platform/graphics/avfoundation/objc/AudioTrackPrivateAVFObjC.mm
    platform/graphics/avfoundation/objc/AudioTrackPrivateMediaSourceAVFObjC.cpp
    platform/graphics/avfoundation/objc/CDMInstanceFairPlayStreamingAVFObjC.mm
    platform/graphics/avfoundation/objc/CDMSessionAVContentKeySession.mm
    platform/graphics/avfoundation/objc/CDMSessionAVFoundationObjC.mm
    platform/graphics/avfoundation/objc/ImageDecoderAVFObjC.mm
    platform/graphics/avfoundation/objc/InbandTextTrackPrivateAVFObjC.mm
    platform/graphics/avfoundation/objc/MediaPlayerPrivateAVFoundationObjC.mm
    platform/graphics/avfoundation/objc/MediaPlayerPrivateMediaSourceAVFObjC.mm
    platform/graphics/avfoundation/objc/MediaSampleAVFObjC.mm
    platform/graphics/avfoundation/objc/MediaSourcePrivateAVFObjC.mm
    platform/graphics/avfoundation/objc/QueuedVideoOutput.mm
    platform/graphics/avfoundation/objc/SourceBufferPrivateAVFObjC.mm
    platform/graphics/avfoundation/objc/VideoTrackPrivateAVFObjC.cpp
    platform/graphics/avfoundation/objc/VideoTrackPrivateMediaSourceAVFObjC.mm
    platform/graphics/avfoundation/objc/WebCoreAVFResourceLoader.mm

    platform/graphics/ca/FrameProcessIndicators.cpp
    platform/graphics/ca/GraphicsLayerCA.cpp
    platform/graphics/ca/PlatformCAAnimation.cpp
    platform/graphics/ca/PlatformCALayer.mm
    platform/graphics/ca/TileController.mm
    platform/graphics/ca/TileCoverageMap.cpp
    platform/graphics/ca/TileGrid.cpp
    platform/graphics/ca/TransformationMatrixCA.cpp

    platform/graphics/ca/cocoa/GraphicsLayerAsyncContentsDisplayDelegateCocoa.mm
    platform/graphics/ca/cocoa/PlatformCAAnimationCocoa.mm
    platform/graphics/ca/cocoa/PlatformCAFiltersCocoa.mm
    platform/graphics/ca/cocoa/PlatformCALayerCocoa.mm
    platform/graphics/ca/cocoa/PlatformDynamicRangeLimitCocoa.mm
    platform/graphics/ca/cocoa/WebSystemBackdropLayer.mm
    platform/graphics/ca/cocoa/WebTiledBackingLayer.mm

    platform/graphics/cg/CGSubimageCacheWithTimer.cpp
    platform/graphics/cg/ColorCG.cpp
    platform/graphics/cg/ColorSpaceCG.cpp
    platform/graphics/cg/FloatPointCG.cpp
    platform/graphics/cg/FloatRectCG.cpp
    platform/graphics/cg/FloatSizeCG.cpp
    platform/graphics/cg/GradientCG.cpp
    platform/graphics/cg/GradientRendererCG.cpp
    platform/graphics/cg/GraphicsContextCG.cpp
    platform/graphics/cg/GraphicsContextGLCG.cpp
    platform/graphics/cg/IOSurfacePool.mm
    platform/graphics/cg/ImageBufferCGBackend.cpp
    platform/graphics/cg/ImageBufferCGBitmapBackend.cpp
    platform/graphics/cg/ImageBufferIOSurfaceBackend.cpp
    platform/graphics/cg/ImageDecoderCG.cpp
    platform/graphics/cg/IntPointCG.cpp
    platform/graphics/cg/IntRectCG.cpp
    platform/graphics/cg/IntSizeCG.cpp
    platform/graphics/cg/NativeImageCG.cpp
    platform/graphics/cg/PathCG.cpp
    platform/graphics/cg/PatternCG.cpp
    platform/graphics/cg/ShareableSpatialImage.h
    platform/graphics/cg/SpatialImageTypes.h
    platform/graphics/cg/TransformationMatrixCG.cpp
    platform/graphics/cg/UTIRegistry.mm

    platform/graphics/cocoa/ANGLEUtilitiesCocoa.mm
    platform/graphics/cocoa/CMUtilities.mm
    platform/graphics/cocoa/FloatRectCocoa.mm
    platform/graphics/cocoa/FontCacheCoreText.cpp
    platform/graphics/cocoa/FontCocoa.cpp
    platform/graphics/cocoa/FontDatabase.cpp
    platform/graphics/cocoa/FontDescriptionCocoa.cpp
    platform/graphics/cocoa/FontFamilySpecificationCoreText.cpp
    platform/graphics/cocoa/FontFamilySpecificationCoreTextCache.cpp
    platform/graphics/cocoa/FontPlatformDataCocoa.mm
    platform/graphics/cocoa/GraphicsContextCocoa.mm
    platform/graphics/cocoa/GraphicsContextGLCocoa.mm
    platform/graphics/cocoa/IOSurface.mm
    platform/graphics/cocoa/IntRectCocoa.mm
    platform/graphics/cocoa/MediaPlayerEnumsCocoa.mm
    platform/graphics/cocoa/TextTransformCocoa.cpp
    platform/graphics/cocoa/UnrealizedCoreTextFont.cpp
    platform/graphics/cocoa/WebActionDisablingCALayerDelegate.mm
    platform/graphics/cocoa/WebCoreCALayerExtras.mm
    platform/graphics/cocoa/WebCoreDecompressionSession.mm
    platform/graphics/cocoa/WebLayer.mm
    platform/graphics/cocoa/WebMAudioUtilitiesCocoa.mm
    platform/graphics/cocoa/WebProcessGraphicsContextGLCocoa.mm

    platform/graphics/coretext/ComplexTextControllerCoreText.mm
    platform/graphics/coretext/FontCascadeCoreText.cpp
    platform/graphics/coretext/FontCoreText.cpp
    platform/graphics/coretext/FontCustomPlatformDataCoreText.cpp
    platform/graphics/coretext/FontPlatformDataCoreText.cpp
    platform/graphics/coretext/GlyphPageCoreText.cpp
    platform/graphics/coretext/SimpleFontDataCoreText.cpp
    platform/graphics/coretext/TextMatrixCoreText.cpp

    platform/graphics/cv/CVUtilities.mm
    platform/graphics/cv/ImageRotationSessionVT.mm
    platform/graphics/cv/PixelBufferConformerCV.cpp
    platform/graphics/cv/PixelBufferConformerCV.mm

    platform/graphics/opentype/OpenTypeCG.cpp
    platform/graphics/opentype/OpenTypeMathData.cpp

    platform/mac/WebCoreView.mm

    platform/mediarecorder/MediaRecorderPrivateWriter.cpp

    platform/mediastream/cocoa/CoreAudioCaptureUnit.mm
    platform/mediastream/cocoa/MockRealtimeVideoSourceCocoa.mm
    platform/mediastream/cocoa/RealtimeOutgoingVideoSourceCocoa.cpp

    platform/mediastream/libwebrtc/LibWebRTCAudioModule.cpp
    platform/mediastream/libwebrtc/LibWebRTCDav1dDecoder.cpp

    platform/network/cf/CertificateInfoCFNet.cpp
    platform/network/cf/CookieStorageSessionCFNet.cpp
    platform/network/cf/DNSResolveQueueCFNet.mm
    platform/network/cf/FormDataStreamCFNet.mm
    platform/network/cf/ResourceRequestCFNet.cpp

    platform/network/cocoa/AuthenticationCocoa.mm
    platform/network/cocoa/BlobDataFileReferenceCocoa.mm
    platform/network/cocoa/CookieCocoa.mm
    platform/network/cocoa/CookieStorageSessionCocoa.mm
    platform/network/cocoa/CredentialCocoa.mm
    platform/network/cocoa/CredentialStorageCocoa.mm
    platform/network/cocoa/FormDataStreamCocoa.mm
    platform/network/cocoa/NetworkLoadMetrics.mm
    platform/network/cocoa/ProtectionSpaceCocoa.mm
    platform/network/cocoa/ResourceErrorCocoa.mm
    platform/network/cocoa/ResourceHandleCocoa.mm
    platform/network/cocoa/ResourceRequestCocoa.mm
    platform/network/cocoa/ResourceResponseCocoa.mm
    platform/network/cocoa/SynchronousLoaderClient.mm
    platform/network/cocoa/UTIUtilities.mm
    platform/network/cocoa/WebCoreNSURLSession.mm
    platform/network/cocoa/WebCoreResourceHandleAsOperationQueueDelegate.mm
    platform/network/cocoa/WebCoreURLResponse.mm

    platform/text/cf/HyphenationCF.cpp

    platform/text/cocoa/LocaleCocoa.mm
    platform/text/cocoa/TextBoundaries.mm

    rendering/TextAutoSizing.cpp

    rendering/cocoa/RenderThemeCocoa.mm

    testing/MockContentFilter.cpp
    testing/MockContentFilterManager.cpp
    testing/MockContentFilterSettings.cpp
    testing/MockParentalControlsURLFilter.mm
)

if (WEBKIT_SDK_IS_MACOS)
list(APPEND WebCore_SOURCES
    accessibility/isolatedtree/mac/AXIsolatedObjectMac.mm
    accessibility/isolatedtree/mac/AXIsolatedTreeMac.mm

    accessibility/mac/AXObjectCacheMac.mm
    accessibility/mac/AccessibilityObjectMac.mm
    accessibility/mac/WebAccessibilityObjectWrapperMac.mm

    editing/mac/EditorMac.mm
    editing/mac/TextUndoInsertionMarkupMac.mm

    loader/images/pdf/mac/PDFDocumentImageMac.mm

    page/mac/EventHandlerMac.mm
    page/mac/ServicesOverlayController.mm
    page/mac/WheelEventDeltaFilterMac.mm

    page/scrolling/mac/ScrollingCoordinatorMac.mm
    page/scrolling/mac/ScrollingTreeFrameScrollingNodeMac.mm
    page/scrolling/mac/ScrollingTreeMac.mm

    platform/audio/mac/AudioHardwareListenerMac.cpp

    platform/gamepad/mac/HIDGamepad.cpp

    platform/graphics/mac/ColorMac.mm
    platform/graphics/mac/GraphicsChecksMac.cpp
    platform/graphics/mac/IconMac.mm

    platform/mac/CursorMac.mm
    platform/mac/KeyEventMac.mm
    platform/mac/LocalCurrentGraphicsContextMac.mm
    platform/mac/NSScrollerImpDetails.mm
    platform/mac/PasteboardMac.mm
    platform/mac/PasteboardWriter.mm
    platform/mac/PlatformEventFactoryMac.mm
    platform/mac/PlatformPasteboardMac.mm
    platform/mac/PlatformScreenMac.mm
    platform/mac/PowerObserverMac.mm
    platform/mac/RevealUtilities.mm
    platform/mac/ScrollAnimatorMac.mm
    platform/mac/ScrollViewMac.mm
    platform/mac/ScrollbarThemeMac.mm
    platform/mac/ScrollingEffectsController.mm
    platform/mac/SuddenTermination.mm
    platform/mac/ThemeMac.mm
    platform/mac/ThreadCheck.mm
    platform/mac/UserActivityMac.mm
    platform/mac/ValidationBubbleMac.mm
    platform/mac/WebCoreFullScreenPlaceholderView.mm
    platform/mac/WebCoreFullScreenWarningView.mm
    platform/mac/WebCoreFullScreenWindow.mm
    platform/mac/WidgetMac.mm

    platform/text/mac/TextCheckingMac.mm

    rendering/mac/RenderThemeMac.mm
)
endif ()

if (WEBKIT_SDK_IS_IOS_FAMILY)
list(APPEND WebCore_SOURCES
    accessibility/AccessibilityMediaHelpers.cpp

    accessibility/ios/AXObjectCacheIOS.mm
    accessibility/ios/AccessibilityObjectIOS.mm
    accessibility/ios/WebAccessibilityObjectWrapperIOS.mm

    editing/ios/EditorIOS.mm

    page/ios/EventHandlerIOS.mm
    page/ios/FrameIOS.mm

    platform/cocoa/WebAVPlayerLayerView.mm

    platform/graphics/ios/IconIOS.mm

    platform/ios/ColorIOS.mm
    platform/ios/DragImageIOS.mm
    platform/ios/KeyEventIOS.mm
    platform/ios/LocalCurrentGraphicsContextIOS.mm
    platform/ios/LocalCurrentTraitCollection.mm
    platform/ios/LocalizedDeviceModel.mm
    platform/ios/PasteboardIOS.mm
    platform/ios/PlatformEventFactoryIOS.mm
    platform/ios/PlatformPasteboardIOS.mm
    platform/ios/PlatformScreenIOS.mm
    platform/ios/ScrollAnimatorIOS.mm
    platform/ios/ScrollViewIOS.mm
    platform/ios/ScrollbarThemeIOS.mm
    platform/ios/ThemeIOS.mm
    platform/ios/UIFoundationSoftLink.mm
    platform/ios/UserAgentIOS.mm
    platform/ios/ValidationBubbleIOS.mm
    platform/ios/WidgetIOS.mm

    platform/ios/wak/WAKAppKitStubs.mm
    platform/ios/wak/WAKClipView.mm
    platform/ios/wak/WAKResponder.mm
    platform/ios/wak/WKUtilities.cpp

    platform/mediastream/ios/MediaCaptureStatusBarManager.mm

    rendering/ios/RenderThemeIOS.mm
)
endif ()

list(APPEND WebCore_USER_AGENT_STYLE_SHEETS
    ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.css
)

list(REMOVE_ITEM WebCore_PRIVATE_FRAMEWORK_HEADERS
    ${WebCore_DERIVED_SOURCES_DIR}/CSSPropertyParsing.h
    ${WebCore_DERIVED_SOURCES_DIR}/CSSSelectorInlines.h
    ${WebCore_DERIVED_SOURCES_DIR}/JSReadableStreamDefaultController.h
    ${WebCore_DERIVED_SOURCES_DIR}/UserAgentParts.h
    ${WebCore_DERIVED_SOURCES_DIR}/UserAgentStyleSheets.h
    ${WebCore_DERIVED_SOURCES_DIR}/WebCoreJSBuiltinInternals.h

    Modules/WebGPU/GPUAdapter.h
    Modules/WebGPU/GPUAdapterInfo.h
    Modules/WebGPU/GPUAddressMode.h
    Modules/WebGPU/GPUAutoLayoutMode.h
    Modules/WebGPU/GPUBindGroup.h
    Modules/WebGPU/GPUBindGroupDescriptor.h
    Modules/WebGPU/GPUBindGroupEntry.h
    Modules/WebGPU/GPUBindGroupLayout.h
    Modules/WebGPU/GPUBindGroupLayoutDescriptor.h
    Modules/WebGPU/GPUBindGroupLayoutEntry.h
    Modules/WebGPU/GPUBlendComponent.h
    Modules/WebGPU/GPUBlendFactor.h
    Modules/WebGPU/GPUBlendOperation.h
    Modules/WebGPU/GPUBlendState.h
    Modules/WebGPU/GPUBuffer.h
    Modules/WebGPU/GPUBufferBinding.h
    Modules/WebGPU/GPUBufferBindingLayout.h
    Modules/WebGPU/GPUBufferBindingType.h
    Modules/WebGPU/GPUBufferDescriptor.h
    Modules/WebGPU/GPUBufferMapState.h
    Modules/WebGPU/GPUBufferUsage.h
    Modules/WebGPU/GPUCanvasAlphaMode.h
    Modules/WebGPU/GPUCanvasConfiguration.h
    Modules/WebGPU/GPUCanvasToneMapping.h
    Modules/WebGPU/GPUCanvasToneMappingMode.h
    Modules/WebGPU/GPUColorDict.h
    Modules/WebGPU/GPUColorTargetState.h
    Modules/WebGPU/GPUColorWrite.h
    Modules/WebGPU/GPUCommandBuffer.h
    Modules/WebGPU/GPUCommandBufferDescriptor.h
    Modules/WebGPU/GPUCommandEncoder.h
    Modules/WebGPU/GPUCommandEncoderDescriptor.h
    Modules/WebGPU/GPUCompareFunction.h
    Modules/WebGPU/GPUCompilationInfo.h
    Modules/WebGPU/GPUCompilationMessage.h
    Modules/WebGPU/GPUCompilationMessageType.h
    Modules/WebGPU/GPUComputePassDescriptor.h
    Modules/WebGPU/GPUComputePassEncoder.h
    Modules/WebGPU/GPUComputePassTimestampWrites.h
    Modules/WebGPU/GPUComputePipeline.h
    Modules/WebGPU/GPUComputePipelineDescriptor.h
    Modules/WebGPU/GPUCullMode.h
    Modules/WebGPU/GPUDepthStencilState.h
    Modules/WebGPU/GPUDevice.h
    Modules/WebGPU/GPUDeviceDescriptor.h
    Modules/WebGPU/GPUDeviceLostInfo.h
    Modules/WebGPU/GPUDeviceLostReason.h
    Modules/WebGPU/GPUError.h
    Modules/WebGPU/GPUErrorFilter.h
    Modules/WebGPU/GPUExtent3DDict.h
    Modules/WebGPU/GPUExternalTexture.h
    Modules/WebGPU/GPUExternalTextureBindingLayout.h
    Modules/WebGPU/GPUExternalTextureDescriptor.h
    Modules/WebGPU/GPUFeatureName.h
    Modules/WebGPU/GPUFilterMode.h
    Modules/WebGPU/GPUFragmentState.h
    Modules/WebGPU/GPUFrontFace.h
    Modules/WebGPU/GPUImageCopyBuffer.h
    Modules/WebGPU/GPUImageCopyExternalImage.h
    Modules/WebGPU/GPUImageCopyTexture.h
    Modules/WebGPU/GPUImageCopyTextureTagged.h
    Modules/WebGPU/GPUImageDataLayout.h
    Modules/WebGPU/GPUIndexFormat.h
    Modules/WebGPU/GPULoadOp.h
    Modules/WebGPU/GPUMapMode.h
    Modules/WebGPU/GPUMultisampleState.h
    Modules/WebGPU/GPUObjectDescriptorBase.h
    Modules/WebGPU/GPUOrigin2DDict.h
    Modules/WebGPU/GPUOrigin3DDict.h
    Modules/WebGPU/GPUOutOfMemoryError.h
    Modules/WebGPU/GPUPipelineDescriptorBase.h
    Modules/WebGPU/GPUPipelineError.h
    Modules/WebGPU/GPUPipelineErrorInit.h
    Modules/WebGPU/GPUPipelineErrorReason.h
    Modules/WebGPU/GPUPipelineLayout.h
    Modules/WebGPU/GPUPipelineLayoutDescriptor.h
    Modules/WebGPU/GPUPowerPreference.h
    Modules/WebGPU/GPUPrimitiveState.h
    Modules/WebGPU/GPUPrimitiveTopology.h
    Modules/WebGPU/GPUProgrammableStage.h
    Modules/WebGPU/GPUQuerySet.h
    Modules/WebGPU/GPUQuerySetDescriptor.h
    Modules/WebGPU/GPUQueryType.h
    Modules/WebGPU/GPUQueue.h
    Modules/WebGPU/GPURenderBundle.h
    Modules/WebGPU/GPURenderBundleDescriptor.h
    Modules/WebGPU/GPURenderBundleEncoder.h
    Modules/WebGPU/GPURenderBundleEncoderDescriptor.h
    Modules/WebGPU/GPURenderPassColorAttachment.h
    Modules/WebGPU/GPURenderPassDepthStencilAttachment.h
    Modules/WebGPU/GPURenderPassDescriptor.h
    Modules/WebGPU/GPURenderPassEncoder.h
    Modules/WebGPU/GPURenderPassLayout.h
    Modules/WebGPU/GPURenderPassTimestampWrites.h
    Modules/WebGPU/GPURenderPipeline.h
    Modules/WebGPU/GPURenderPipelineDescriptor.h
    Modules/WebGPU/GPURequestAdapterOptions.h
    Modules/WebGPU/GPUSampler.h
    Modules/WebGPU/GPUSamplerBindingLayout.h
    Modules/WebGPU/GPUSamplerBindingType.h
    Modules/WebGPU/GPUSamplerDescriptor.h
    Modules/WebGPU/GPUShaderModule.h
    Modules/WebGPU/GPUShaderModuleCompilationHint.h
    Modules/WebGPU/GPUShaderModuleDescriptor.h
    Modules/WebGPU/GPUShaderStage.h
    Modules/WebGPU/GPUStencilFaceState.h
    Modules/WebGPU/GPUStencilOperation.h
    Modules/WebGPU/GPUStorageTextureAccess.h
    Modules/WebGPU/GPUStorageTextureBindingLayout.h
    Modules/WebGPU/GPUStoreOp.h
    Modules/WebGPU/GPUSupportedFeatures.h
    Modules/WebGPU/GPUSupportedLimits.h
    Modules/WebGPU/GPUTexture.h
    Modules/WebGPU/GPUTextureAspect.h
    Modules/WebGPU/GPUTextureBindingLayout.h
    Modules/WebGPU/GPUTextureDescriptor.h
    Modules/WebGPU/GPUTextureDimension.h
    Modules/WebGPU/GPUTextureSampleType.h
    Modules/WebGPU/GPUTextureView.h
    Modules/WebGPU/GPUTextureViewDescriptor.h
    Modules/WebGPU/GPUTextureViewDimension.h
    Modules/WebGPU/GPUUncapturedErrorEvent.h
    Modules/WebGPU/GPUUncapturedErrorEventInit.h
    Modules/WebGPU/GPUValidationError.h
    Modules/WebGPU/GPUVertexAttribute.h
    Modules/WebGPU/GPUVertexBufferLayout.h
    Modules/WebGPU/GPUVertexFormat.h
    Modules/WebGPU/GPUVertexState.h
    Modules/WebGPU/GPUVertexStepMode.h

    Modules/WebGPU/Implementation/WebGPUCompositorIntegrationImpl.h
    Modules/WebGPU/Implementation/WebGPUImpl.h

    Modules/compression/CompressionStreamEncoder.h
    Modules/compression/DecompressionStreamDecoder.h
    Modules/compression/Formats.h

    Modules/encryptedmedia/CDM.h

    Modules/encryptedmedia/legacy/LegacyCDMPrivateClearKey.h

    Modules/fetch/FetchBodyConsumer.h
    Modules/fetch/FetchBodySource.h
    Modules/fetch/FetchRequestInit.h
    Modules/fetch/FetchResponse.h

    Modules/filesystem/StorageManagerFileSystem.h

    Modules/indexeddb/IDBActiveDOMObjectInlines.h
    Modules/indexeddb/IDBCursor.h
    Modules/indexeddb/IDBIndex.h
    Modules/indexeddb/IDBObjectStore.h

    Modules/mediasession/MediaImage.h
    Modules/mediasession/MediaMetadata.h
    Modules/mediasession/MediaMetadataInit.h

    Modules/mediastream/RTCIceCandidate.h
    Modules/mediastream/RTCRtpTransceiver.h
    Modules/mediastream/RTCSessionDescription.h
    Modules/mediastream/RTCStatsReport.h

    Modules/permissions/MainThreadPermissionObserver.h
    Modules/permissions/MainThreadPermissionObserverIdentifier.h

    Modules/reporting/ReportingObserver.h
    Modules/reporting/ReportingObserverCallback.h

    Modules/storage/StorageManager.h

    Modules/streams/ReadableStreamSource.h
    Modules/streams/ReadableStreamToSharedBufferSink.h

    Modules/webcodecs/WebCodecsBase.h

    Modules/webxr/XRHitTestTrackableType.h

    accessibility/AXAttributeCacheScope.h
    accessibility/AXComputedObjectAttributeCache.h
    accessibility/AXGeometryManager.h
    accessibility/AXListHelpers.h
    accessibility/AXLogger.h
    accessibility/AXNotifications.h
    accessibility/AXObjectCacheInlines.h
    accessibility/AccessibilityMenuListPopup.h
    accessibility/AccessibilityNodeObject.h
    accessibility/AccessibilityObjectInlines.h
    accessibility/AccessibilityRenderObject.h

    animation/CustomAnimationOptions.h
    animation/KeyframeAnimationOptions.h
    animation/KeyframeEffect.h

    bindings/js/CachedModuleScriptLoader.h
    bindings/js/JSDOMConvertXPathNSResolver.h
    bindings/js/JSEventListener.h
    bindings/js/ReadableStreamDefaultController.h
    bindings/js/WebAssemblyCachedScriptSourceProvider.h
    bindings/js/WebAssemblyScriptSourceCode.h

    contentextensions/SerializedNFA.h

    css/CSSComputedStyleDeclaration.h
    css/CSSCounterValue.h
    css/CSSFontPaletteValuesRule.h
    css/CSSQuadValue.h
    css/CSSRectValue.h
    css/CSSRegisteredCustomProperty.h
    css/DOMCSSPaintWorklet.h
    css/Quad.h
    css/ShorthandSerializer.h
    css/StyleRuleImport.h

    dom/CaretPosition.h
    dom/CheckVisibilityOptions.h
    dom/CommandEvent.h
    dom/EventTargetConcrete.h
    dom/LoadableClassicScript.h
    dom/NameValidation.h
    dom/PopoverData.h
    dom/ScriptRunner.h
    dom/StartViewTransitionOptions.h
    dom/ToggleEvent.h
    dom/ViewTransition.h
    dom/ViewTransitionTypeSet.h
    dom/ViewTransitionUpdateCallback.h

    editing/EditCommand.h

    html/HTMLArticleElement.h
    html/HTMLAudioElement.h
    html/Origin.h
    html/PDFJSDocument.h


    layout/floats/FloatingContext.h


    layout/formattingContexts/block/BlockFormattingState.h



    layout/formattingContexts/grid/AxisConstraint.h
    layout/formattingContexts/grid/GridAreaLines.h
    layout/formattingContexts/grid/GridContainerBaselines.h
    layout/formattingContexts/grid/GridFormattingContext.h
    layout/formattingContexts/grid/GridLayoutConstraints.h
    layout/formattingContexts/grid/GridTypeAliases.h

    layout/formattingContexts/inline/InlineContentAligner.h
    layout/formattingContexts/inline/InlineContentCache.h
    layout/formattingContexts/inline/InlineContentConstrainer.h
    layout/formattingContexts/inline/InlineFormattingConstraints.h
    layout/formattingContexts/inline/InlineFormattingContext.h
    layout/formattingContexts/inline/InlineFormattingUtils.h
    layout/formattingContexts/inline/InlineLineBoxBuilder.h
    layout/formattingContexts/inline/InlineLineBoxVerticalAligner.h
    layout/formattingContexts/inline/IntrinsicWidthHandler.h
    layout/formattingContexts/inline/TextOnlySimpleLineBuilder.h

    layout/formattingContexts/inline/display/InlineDisplayContentBuilder.h
    layout/formattingContexts/inline/display/InlineDisplayLineBuilder.h

    layout/formattingContexts/inline/invalidation/InlineDamage.h
    layout/formattingContexts/inline/invalidation/InlineInvalidation.h

    layout/formattingContexts/inline/ruby/RubyFormattingContext.h


    layout/integration/LayoutIntegrationBoxGeometryUpdater.h
    layout/integration/LayoutIntegrationBoxTreeUpdater.h

    layout/integration/grid/LayoutIntegrationGridContent.h
    layout/integration/grid/LayoutIntegrationGridLayout.h

    layout/integration/inline/LayoutIntegrationInlineContentBuilder.h
    layout/integration/inline/LayoutIntegrationInlineContentPainter.h
    layout/integration/inline/LayoutIntegrationLineLayout.h
    layout/integration/inline/LineSelection.h

    layout/layouttree/LayoutContainingBlockChainIterator.h

    loader/FrameMemoryMonitor.h
    loader/LinkPreloadResourceClients.h

    loader/archive/ArchiveResourceCollection.h

    loader/archive/mhtml/MHTMLArchive.h

    loader/cache/CachedCSSStyleSheet.h
    loader/cache/CachedFontLoadRequest.h

    page/DOMSelection.h
    page/GetComposedRangesOptions.h
    page/NavigationNavigationType.h
    page/NavigatorLoginStatus.h
    page/NavigatorUAData.h
    page/UADataValues.h
    page/UALowEntropyJSON.h
    page/WebKitNamespace.h

    platform/AbortableTaskQueue.h
    platform/PlatformTouchEvent.h
    platform/PlatformTouchPoint.h
    platform/StringEntropyHelpers.h

    platform/encryptedmedia/CDMUtilities.h

    platform/generic/ScrollbarsControllerGeneric.h

    platform/graphics/ColorInterpolation.h
    platform/graphics/ColorNormalization.h
    platform/graphics/Damage.h
    platform/graphics/FloatPolygon.h
    platform/graphics/FontFamilySpecificationNull.h
    platform/graphics/FontRenderOptions.h
    platform/graphics/GraphicsLayerTransform.h
    platform/graphics/PathStream.h
    platform/graphics/PlatformDisplay.h
    platform/graphics/TrackBuffer.h

    platform/graphics/angle/ANGLEHeaders.h

    platform/graphics/egl/BitmapTexture.h
    platform/graphics/egl/BitmapTexturePool.h
    platform/graphics/egl/GLContext.h
    platform/graphics/egl/GLContextWrapper.h
    platform/graphics/egl/GLDisplay.h
    platform/graphics/egl/GLFence.h

    platform/graphics/opentype/OpenTypeVerticalData.h

    platform/graphics/transforms/TransformState.h

    platform/mediarecorder/MediaRecorderPrivateAVFImpl.h

    platform/mediastream/AudioTrackPrivateMediaStream.h
    platform/mediastream/RTCIceConnectionState.h
    platform/mediastream/RTCPeerConnectionHandlerClient.h
    platform/mediastream/VideoTrackPrivateMediaStream.h

    platform/mock/mediasource/MockMediaSourcePrivate.h
    platform/mock/mediasource/MockSourceBufferPrivate.h

    platform/network/DNSResolveQueue.h

    platform/video-codecs/BitReader.h

    platform/xr/XRHitTestSourceIdentifier.h

    rendering/LineClampUpdater.h
    rendering/RenderFrame.h
    rendering/RenderLayoutState.h
    rendering/RenderListItem.h
    rendering/RenderMediaInlines.h
    rendering/RenderModel.h

    rendering/paint/EllipsisBoxPainter.h

    rendering/shapes/PolygonLayoutShape.h

    rendering/svg/legacy/LegacyRenderSVGModelObject.h

    style/StyleTreeResolver.h

    svg/SVGAngle.h
    svg/SVGElement.h
    svg/SVGLengthList.h
    svg/SVGNumberList.h
    svg/SVGPreserveAspectRatio.h

    workers/WorkerAnimationController.h

    workers/service/InstallEvent.h

    workers/shared/SharedWorkerScriptLoader.h

    xml/CustomXPathNSResolver.h
)


list(APPEND WebCore_PRIVATE_FRAMEWORK_HEADERS
    Modules/ShapeDetection/Implementation/Cocoa/BarcodeDetectorImplementation.h
    Modules/ShapeDetection/Implementation/Cocoa/FaceDetectorImplementation.h
    Modules/ShapeDetection/Implementation/Cocoa/TextDetectorImplementation.h

    Modules/WebGPU/GraphicsContextGLANGLEWebGPU.h

    Modules/airplay/WebMediaSessionManager.h
    Modules/airplay/WebMediaSessionManagerClient.h

    Modules/applepay/ApplePayAutomaticReloadPaymentRequest.h
    Modules/applepay/ApplePayCouponCodeUpdate.h
    Modules/applepay/ApplePayDateComponents.h
    Modules/applepay/ApplePayDateComponentsRange.h
    Modules/applepay/ApplePayDeferredPaymentRequest.h
    Modules/applepay/ApplePayDetailsUpdateBase.h
    Modules/applepay/ApplePayError.h
    Modules/applepay/ApplePayErrorCode.h
    Modules/applepay/ApplePayErrorContactField.h
    Modules/applepay/ApplePayLineItem.h
    Modules/applepay/ApplePayPaymentMethodUpdate.h
    Modules/applepay/ApplePayPaymentOrderDetails.h
    Modules/applepay/ApplePayPaymentTiming.h
    Modules/applepay/ApplePayPaymentTokenContext.h
    Modules/applepay/ApplePayRecurringPaymentDateUnit.h
    Modules/applepay/ApplePayRecurringPaymentRequest.h
    Modules/applepay/ApplePayReferenceRequest.h
    Modules/applepay/ApplePaySetupConfiguration.h
    Modules/applepay/ApplePaySetupFeatureWebCore.h
    Modules/applepay/ApplePayShippingContactEditingMode.h
    Modules/applepay/ApplePayShippingContactUpdate.h
    Modules/applepay/ApplePayShippingMethod.h
    Modules/applepay/ApplePayShippingMethodUpdate.h
    Modules/applepay/PaymentInstallmentConfigurationWebCore.h
    Modules/applepay/PaymentSessionError.h
    Modules/applepay/PaymentSummaryItems.h

    Modules/encryptedmedia/legacy/LegacyCDM.h
    Modules/encryptedmedia/legacy/LegacyCDMPrivate.h

    Modules/mediasession/CallToActionLabel.h
    Modules/mediasession/MediaPositionState.h
    Modules/mediasession/MediaSession.h
    Modules/mediasession/MediaSessionAction.h
    Modules/mediasession/MediaSessionActionDetails.h
    Modules/mediasession/MediaSessionActionHandler.h
    Modules/mediasession/MediaSessionActionHandlerOptions.h
    Modules/mediasession/MediaSessionCoordinator.h
    Modules/mediasession/MediaSessionCoordinatorPrivate.h
    Modules/mediasession/MediaSessionCoordinatorState.h
    Modules/mediasession/MediaSessionPlaybackState.h
    Modules/mediasession/MediaSessionReadyState.h
    Modules/mediasession/NavigatorMediaSession.h

    Modules/webauthn/AuthenticatorAssertionResponse.h
    Modules/webauthn/AuthenticatorAttachment.h
    Modules/webauthn/AuthenticatorAttestationResponse.h
    Modules/webauthn/AuthenticatorResponse.h

    Modules/webauthn/fido/Pin.h

    accessibility/cocoa/WebAccessibilityObjectWrapperBase.h

    accessibility/ios/AXRemoteTokenIOS.h

    bridge/objc/WebScriptObject.h
    bridge/objc/WebScriptObjectPrivate.h

    crypto/CommonCryptoUtilities.h
    crypto/CryptoAlgorithmIdentifier.h
    crypto/CryptoKey.h
    crypto/CryptoKeyPair.h
    crypto/CryptoKeyType.h
    crypto/CryptoKeyUsage.h

    crypto/keys/CryptoAesKeyAlgorithm.h
    crypto/keys/CryptoEcKeyAlgorithm.h
    crypto/keys/CryptoHmacKeyAlgorithm.h
    crypto/keys/CryptoKeyAES.h
    crypto/keys/CryptoKeyAlgorithm.h
    crypto/keys/CryptoKeyEC.h
    crypto/keys/CryptoKeyHMAC.h
    crypto/keys/CryptoRsaHashedKeyAlgorithm.h
    crypto/keys/CryptoRsaKeyAlgorithm.h

    dom/EventLoop.h
    dom/WindowEventLoop.h

    editing/cocoa/AlternativeTextContextController.h
    editing/cocoa/AlternativeTextUIController.h
    editing/cocoa/AttributedString.h
    editing/cocoa/AutofillElements.h
    editing/cocoa/DataDetection.h
    editing/cocoa/DataDetectorType.h
    editing/cocoa/DictionaryLookup.h
    editing/cocoa/EditingHTMLConverter.h
    editing/cocoa/NodeHTMLConverter.h
    editing/cocoa/TextAlternativeWithRange.h
    editing/cocoa/TextAttachmentForSerialization.h

    loader/archive/cf/LegacyWebArchive.h

    loader/cache/CachedRawResource.h

    loader/cocoa/LoaderNSURLExtras.h

    loader/images/pdf/PDFDocumentImage.h

    page/CaptionUserPreferencesMediaAF.h

    page/cocoa/ContentChangeObserver.h
    page/cocoa/DOMTimerHoldingTank.h
    page/cocoa/DataDetectionResultsStorage.h
    page/cocoa/DataDetectorElementInfo.h
    page/cocoa/ImageOverlayDataDetectionResultIdentifier.h
    page/cocoa/WebCoreFrameView.h
    page/cocoa/WebTextIndicatorLayer.h

    page/ios/WebEventRegion.h

    page/scrolling/ScrollingStateOverflowScrollProxyNode.h

    page/scrolling/cocoa/ScrollingTreeFixedNodeCocoa.h
    page/scrolling/cocoa/ScrollingTreeOverflowScrollProxyNodeCocoa.h
    page/scrolling/cocoa/ScrollingTreePositionedNodeCocoa.h
    page/scrolling/cocoa/ScrollingTreeStickyNodeCocoa.h

    page/writing-tools/TextEffectController.h

    platform/CaptionPreferencesDelegate.h
    platform/FrameRateMonitor.h
    platform/MainThreadSharedTimer.h
    platform/PictureInPictureSupport.h
    platform/PlatformContentFilter.h
    platform/ScrollAlignment.h
    platform/ScrollAnimation.h
    platform/ScrollSnapAnimatorState.h
    platform/ScrollingEffectsController.h
    platform/SharedTimer.h
    platform/SystemSoundManager.h
    platform/TextRecognitionResult.h
    platform/WebCoreMainThread.h

    platform/audio/cocoa/AudioOutputUnitAdaptor.h
    platform/audio/cocoa/AudioSampleBufferList.h
    platform/audio/cocoa/AudioSampleDataConverter.h
    platform/audio/cocoa/AudioSampleDataSource.h
    platform/audio/cocoa/AudioSessionCocoa.h
    platform/audio/cocoa/AudioUtilitiesCocoa.h
    platform/audio/cocoa/CAAudioStreamDescription.h
    platform/audio/cocoa/CARingBuffer.h
    platform/audio/cocoa/MediaSessionManagerCocoa.h
    platform/audio/cocoa/SpatialAudioExperienceHelper.h
    platform/audio/cocoa/SpatialAudioPlaybackHelper.h
    platform/audio/cocoa/WebAudioBufferList.h

    platform/audio/ios/MediaSessionHelperIOS.h
    platform/audio/ios/MediaSessionManagerIOS.h

    platform/cf/MediaAccessibilitySoftLink.h

    platform/cocoa/AppleVisualEffect.h
    platform/cocoa/CocoaBezierPath.h
    platform/cocoa/CocoaView.h
    platform/cocoa/CocoaWritingToolsTypes.h
    platform/cocoa/CoreLocationGeolocationProvider.h
    platform/cocoa/CoreVideoExtras.h
    platform/cocoa/CoreVideoSoftLink.h
    platform/cocoa/LocalCurrentGraphicsContext.h
    platform/cocoa/NSURLUtilities.h
    platform/cocoa/NetworkExtensionContentFilter.h
    platform/cocoa/ParentalControlsContentFilter.h
    platform/cocoa/ParentalControlsURLFilter.h
    platform/cocoa/ParentalControlsURLFilterParameters.h
    platform/cocoa/PlatformTextAlternatives.h
    platform/cocoa/PlatformViewController.h
    platform/cocoa/PlaybackSessionInterfaceAVKitLegacy.h
    platform/cocoa/PlaybackSessionInterfaceCocoa.h
    platform/cocoa/PlaybackSessionModel.h
    platform/cocoa/PlaybackSessionModel.serialization.in
    platform/cocoa/PlaybackSessionModelMediaElement.h
    platform/cocoa/PowerSourceNotifier.h
    platform/cocoa/SearchPopupMenuCocoa.h
    platform/cocoa/SharedVideoFrameInfo.h
    platform/cocoa/StringUtilities.h
    platform/cocoa/SystemBattery.h
    platform/cocoa/SystemVersion.h
    platform/cocoa/VideoFullscreenCaptions.h
    platform/cocoa/VideoPresentationInterfaceCocoa.h
    platform/cocoa/VideoPresentationLayerProvider.h
    platform/cocoa/VideoPresentationModel.h
    platform/cocoa/VideoPresentationModelVideoElement.h
    platform/cocoa/WebAVPlayerController.h
    platform/cocoa/WebAVPlayerLayer.h
    platform/cocoa/WebAVPlayerLayerView.h
    platform/cocoa/WebCoreNSURLExtras.h
    platform/cocoa/WebCoreObjCExtras.h
    platform/cocoa/WebKitAvailability.h
    platform/cocoa/WebNSAttributedStringExtras.h

    platform/gamepad/cocoa/GameControllerGamepadProvider.h
    platform/gamepad/cocoa/GameControllerSPI.h
    platform/gamepad/cocoa/GameControllerSoftLink.h

    platform/graphics/ImageDecoder.h
    platform/graphics/ImageDecoderIdentifier.h
    platform/graphics/ImageUtilities.h
    platform/graphics/MIMETypeCache.h
    platform/graphics/MediaPlaybackTargetWirelessPlayback.h
    platform/graphics/MediaSourceTypeSupportedCache.h
    platform/graphics/Model.h

    platform/graphics/angle/ANGLEUtilities.h

    platform/graphics/avfoundation/AudioSourceProviderAVFObjC.h
    platform/graphics/avfoundation/AudioVideoRendererAVFObjC.h
    platform/graphics/avfoundation/ISOFairPlayStreamingPsshBox.h
    platform/graphics/avfoundation/ImageDecoderFactoryAVF.h
    platform/graphics/avfoundation/InbandTextTrackPrivateAVF.h
    platform/graphics/avfoundation/MediaPlaybackTargetCocoa.h
    platform/graphics/avfoundation/MediaPlayerPrivateAVFoundation.h
    platform/graphics/avfoundation/SampleBufferDisplayLayer.h
    platform/graphics/avfoundation/WebAVSampleBufferListener.h
    platform/graphics/avfoundation/WebMediaSessionManagerMac.h

    platform/graphics/avfoundation/objc/AVAssetMIMETypeCache.h
    platform/graphics/avfoundation/objc/ImageDecoderAVFObjC.h
    platform/graphics/avfoundation/objc/LocalSampleBufferDisplayLayer.h
    platform/graphics/avfoundation/objc/MediaPlayerPrivateAVFoundationObjC.h
    platform/graphics/avfoundation/objc/MediaPlayerPrivateMediaStreamAVFObjC.h
    platform/graphics/avfoundation/objc/MediaSampleAVFObjC.h
    platform/graphics/avfoundation/objc/VideoLayerManagerObjC.h

    platform/graphics/ca/FrameProcessIndicators.h
    platform/graphics/ca/GraphicsLayerCA.h
    platform/graphics/ca/PlatformCAAnimation.h
    platform/graphics/ca/PlatformCAFilters.h
    platform/graphics/ca/PlatformCALayer.h
    platform/graphics/ca/PlatformCALayerClient.h
    platform/graphics/ca/PlatformCALayerDelegatedContents.h
    platform/graphics/ca/TileController.h

    platform/graphics/ca/cocoa/ContentsFormatCocoa.h
    platform/graphics/ca/cocoa/PlatformCAAnimationCocoa.h
    platform/graphics/ca/cocoa/PlatformCALayerCocoa.h
    platform/graphics/ca/cocoa/PlatformDynamicRangeLimitCocoa.h

    platform/graphics/cg/CGContextStateSaver.h
    platform/graphics/cg/CGWindowUtilities.h
    platform/graphics/cg/ColorSpaceCG.h
    platform/graphics/cg/GradientRendererCG.h
    platform/graphics/cg/GraphicsContextCG.h
    platform/graphics/cg/IOSurfacePool.h
    platform/graphics/cg/ImageBufferCGBackend.h
    platform/graphics/cg/ImageBufferCGBitmapBackend.h
    platform/graphics/cg/ImageBufferIOSurfaceBackend.h
    platform/graphics/cg/ImageDecoderCG.h
    platform/graphics/cg/PDFDocumentBuffer.h
    platform/graphics/cg/PathCG.h
    platform/graphics/cg/ShareableSpatialImage.h
    platform/graphics/cg/SpatialImageTypes.h
    platform/graphics/cg/UTIRegistry.h

    platform/graphics/cocoa/AV1UtilitiesCocoa.h
    platform/graphics/cocoa/CMUtilities.h
    platform/graphics/cocoa/CVPixelBufferUtilities.h
    platform/graphics/cocoa/ColorCocoa.h
    platform/graphics/cocoa/DynamicContentScalingDisplayList.h
    platform/graphics/cocoa/FontCacheCoreText.h
    platform/graphics/cocoa/FontCascadeCocoaInlines.h
    platform/graphics/cocoa/FontCocoa.h
    platform/graphics/cocoa/FontDatabase.h
    platform/graphics/cocoa/FontFamilySpecificationCoreText.h
    platform/graphics/cocoa/FontFamilySpecificationCoreTextCache.h
    platform/graphics/cocoa/GraphicsContextGLCocoa.h
    platform/graphics/cocoa/H264UtilitiesCocoa.h
    platform/graphics/cocoa/HEVCUtilitiesCocoa.h
    platform/graphics/cocoa/IOSurface.h
    platform/graphics/cocoa/IOSurfaceDrawingBuffer.h
    platform/graphics/cocoa/ISOBMFFPreParser.h
    platform/graphics/cocoa/ISOBMFFTrackInfoParser.h
    platform/graphics/cocoa/MediaPlayerEnumsCocoa.h
    platform/graphics/cocoa/MeshGradientRendererMetal.h
    platform/graphics/cocoa/NativeImageCocoa.h
    platform/graphics/cocoa/NullPlaybackSessionInterface.h
    platform/graphics/cocoa/NullVideoPresentationInterface.h
    platform/graphics/cocoa/PDFKitDocument.h
    platform/graphics/cocoa/PeriodicSharedTimer.h
    platform/graphics/cocoa/ShareableCVPixelBuffer.h
    platform/graphics/cocoa/ShareableCVPixelFormat.h
    platform/graphics/cocoa/ShareableGainMap.h
    platform/graphics/cocoa/SourceBufferParser.h
    platform/graphics/cocoa/SystemFontDatabaseCoreText.h
    platform/graphics/cocoa/TextTrackRepresentationCocoa.h
    platform/graphics/cocoa/VP9UtilitiesCocoa.h
    platform/graphics/cocoa/VideoMediaSampleRenderer.h
    platform/graphics/cocoa/VideoTargetCocoa.h
    platform/graphics/cocoa/WebActionDisablingCALayerDelegate.h
    platform/graphics/cocoa/WebCoreCALayerExtras.h
    platform/graphics/cocoa/WebCoreDecompressionSession.h
    platform/graphics/cocoa/WebLayer.h
    platform/graphics/cocoa/WebMAudioUtilitiesCocoa.h

    platform/graphics/cv/CVUtilities.h
    platform/graphics/cv/ImageRotationSessionVT.h
    platform/graphics/cv/PixelBufferConformerCV.h
    platform/graphics/cv/PixelBufferConverterCV.h
    platform/graphics/cv/PlanarImageConverterCV.h
    platform/graphics/cv/VideoFrameCV.h

    platform/ios/AbstractPasteboard.h
    platform/ios/DeviceOrientationUpdateProvider.h
    platform/ios/KeyEventCodesIOS.h
    platform/ios/LegacyTileCache.h
    platform/ios/LocalCurrentTraitCollection.h
    platform/ios/LocalizedDeviceModel.h
    platform/ios/MotionManagerClient.h
    platform/ios/PlatformEventFactoryIOS.h
    platform/ios/PlaybackSessionInterfaceTVOS.h
    platform/ios/QuickLook.h
    platform/ios/TileControllerMemoryHandlerIOS.h
    platform/ios/UIViewControllerUtilities.h
    platform/ios/VideoPresentationInterfaceAVKitLegacy.h
    platform/ios/VideoPresentationInterfaceIOS.h
    platform/ios/VideoPresentationInterfaceTVOS.h
    platform/ios/WebBackgroundTaskController.h
    platform/ios/WebCoreMotionManager.h
    platform/ios/WebEvent.h
    platform/ios/WebEventPrivate.h
    platform/ios/WebItemProviderPasteboard.h
    platform/ios/WebSQLiteDatabaseTrackerClient.h
    platform/ios/WebVideoFullscreenControllerAVKit.h

    platform/ios/wak/FloatingPointEnvironment.h
    platform/ios/wak/WAKAppKitStubs.h
    platform/ios/wak/WAKClipView.h
    platform/ios/wak/WAKResponder.h
    platform/ios/wak/WAKScrollView.h
    platform/ios/wak/WAKWindow.h
    platform/ios/wak/WKContentObservation.h
    platform/ios/wak/WKGraphics.h
    platform/ios/wak/WKTypes.h
    platform/ios/wak/WKUtilities.h
    platform/ios/wak/WKView.h
    platform/ios/wak/WKViewPrivate.h
    platform/ios/wak/WebCoreThread.h
    platform/ios/wak/WebCoreThreadInternal.h
    platform/ios/wak/WebCoreThreadMessage.h
    platform/ios/wak/WebCoreThreadRun.h
    platform/ios/wak/WebCoreThreadSystemInterface.h

    platform/mediarecorder/MediaRecorderPrivateOptions.h

    platform/mediastream/AudioMediaStreamTrackRenderer.h
    platform/mediastream/RealtimeIncomingVideoSource.h
    platform/mediastream/RealtimeMediaSourceIdentifier.h

    platform/mediastream/cocoa/AVVideoCaptureSource.h
    platform/mediastream/cocoa/AudioMediaStreamTrackRendererInternalUnit.h
    platform/mediastream/cocoa/AudioMediaStreamTrackRendererUnit.h
    platform/mediastream/cocoa/BaseAudioCaptureUnit.h
    platform/mediastream/cocoa/BaseAudioMediaStreamTrackRendererUnit.h
    platform/mediastream/cocoa/CoreAudioCaptureDeviceManager.h
    platform/mediastream/cocoa/CoreAudioCaptureSource.h
    platform/mediastream/cocoa/CoreAudioCaptureUnit.h
    platform/mediastream/cocoa/DisplayCaptureSourceCocoa.h
    platform/mediastream/cocoa/RealtimeIncomingVideoSourceCocoa.h
    platform/mediastream/cocoa/ScreenCaptureKitCaptureSource.h
    platform/mediastream/cocoa/ScreenCaptureKitSelection.h
    platform/mediastream/cocoa/ScreenCaptureKitSharingSessionManager.h
    platform/mediastream/cocoa/WebAudioSourceProviderCocoa.h

    platform/mediastream/ios/AVAudioSessionCaptureDeviceManager.h

    platform/mediastream/libwebrtc/LibWebRTCProviderCocoa.h
    platform/mediastream/libwebrtc/VideoFrameLibWebRTC.h

    platform/network/cf/AuthenticationChallenge.h
    platform/network/cf/CertificateInfo.h
    platform/network/cf/ResourceError.h
    platform/network/cf/ResourceRequest.h
    platform/network/cf/ResourceRequestCFNet.h
    platform/network/cf/ResourceResponse.h

    platform/network/cocoa/AuthenticationCocoa.h
    platform/network/cocoa/CredentialCocoa.h
    platform/network/cocoa/FormDataStreamCocoa.h
    platform/network/cocoa/HTTPCookieAcceptPolicyCocoa.h
    platform/network/cocoa/ProtectionSpaceCocoa.h
    platform/network/cocoa/RangeResponseGenerator.h
    platform/network/cocoa/UTIUtilities.h
    platform/network/cocoa/WebCoreNSURLSession.h
    platform/network/cocoa/WebCoreURLResponse.h

    platform/network/ios/LegacyPreviewLoaderClient.h
    platform/network/ios/WebCoreURLResponseIOS.h

    platform/video-codecs/cocoa/GPUVideoDecoder.h
    platform/video-codecs/cocoa/GPUVideoEncoder.h

    platform/xr/cocoa/PlatformXRPose.h

    rendering/cocoa/RenderThemeCocoa.h

    rendering/ios/RenderThemeIOS.h

    testing/MockWebAuthenticationConfiguration.h

    testing/cocoa/WebViewVisualIdentificationOverlay.h
)

list(APPEND WebCore_PRIVATE_FRAMEWORK_HEADERS
    accessibility/cocoa/CocoaAccessibilityConstants.h
)

list(APPEND WebCore_IDL_FILES
    Modules/applepay/ApplePayAutomaticReloadPaymentRequest.idl
    Modules/applepay/ApplePayCancelEvent.idl
    Modules/applepay/ApplePayContactField.idl
    Modules/applepay/ApplePayCouponCodeChangedEvent.idl
    Modules/applepay/ApplePayCouponCodeDetails.idl
    Modules/applepay/ApplePayCouponCodeUpdate.idl
    Modules/applepay/ApplePayDateComponents.idl
    Modules/applepay/ApplePayDateComponentsRange.idl
    Modules/applepay/ApplePayDeferredPaymentRequest.idl
    Modules/applepay/ApplePayDelegateSessionUpdate.idl
    Modules/applepay/ApplePayDetailsUpdateBase.idl
    Modules/applepay/ApplePayDisbursementRequest.idl
    Modules/applepay/ApplePayError.idl
    Modules/applepay/ApplePayErrorCode.idl
    Modules/applepay/ApplePayErrorContactField.idl
    Modules/applepay/ApplePayFeature.idl
    Modules/applepay/ApplePayInstallmentConfiguration.idl
    Modules/applepay/ApplePayInstallmentItem.idl
    Modules/applepay/ApplePayInstallmentItemType.idl
    Modules/applepay/ApplePayInstallmentRetailChannel.idl
    Modules/applepay/ApplePayLaterAvailability.idl
    Modules/applepay/ApplePayLineItem.idl
    Modules/applepay/ApplePayMerchantCapability.idl
    Modules/applepay/ApplePayPayment.idl
    Modules/applepay/ApplePayPaymentAuthorizationResult.idl
    Modules/applepay/ApplePayPaymentAuthorizedEvent.idl
    Modules/applepay/ApplePayPaymentContact.idl
    Modules/applepay/ApplePayPaymentMethod.idl
    Modules/applepay/ApplePayPaymentMethodSelectedEvent.idl
    Modules/applepay/ApplePayPaymentMethodType.idl
    Modules/applepay/ApplePayPaymentMethodUpdate.idl
    Modules/applepay/ApplePayPaymentOrderDetails.idl
    Modules/applepay/ApplePayPaymentPass.idl
    Modules/applepay/ApplePayPaymentRequest.idl
    Modules/applepay/ApplePayPaymentTiming.idl
    Modules/applepay/ApplePayPaymentTokenContext.idl
    Modules/applepay/ApplePayRecurringPaymentDateUnit.idl
    Modules/applepay/ApplePayRecurringPaymentRequest.idl
    Modules/applepay/ApplePayReferenceRequest.idl
    Modules/applepay/ApplePayReferenceSession.idl
    Modules/applepay/ApplePayRequestBase.idl
    Modules/applepay/ApplePaySession.idl
    Modules/applepay/ApplePaySessionError.idl
    Modules/applepay/ApplePaySetup.idl
    Modules/applepay/ApplePaySetupConfiguration.idl
    Modules/applepay/ApplePaySetupFeature.idl
    Modules/applepay/ApplePaySetupFeatureState.idl
    Modules/applepay/ApplePaySetupFeatureType.idl
    Modules/applepay/ApplePayShippingContactEditingMode.idl
    Modules/applepay/ApplePayShippingContactSelectedEvent.idl
    Modules/applepay/ApplePayShippingContactUpdate.idl
    Modules/applepay/ApplePayShippingMethod.idl
    Modules/applepay/ApplePayShippingMethodSelectedEvent.idl
    Modules/applepay/ApplePayShippingMethodUpdate.idl
    Modules/applepay/ApplePayValidateMerchantEvent.idl

    Modules/applepay-ams-ui/ApplePayAMSUIRequest.idl

    Modules/applepay/paymentrequest/ApplePayModifier.idl
    Modules/applepay/paymentrequest/ApplePayPaymentCompleteDetails.idl
    Modules/applepay/paymentrequest/ApplePayRequest.idl
)

set(FEATURE_DEFINES_OBJECTIVE_C "LANGUAGE_OBJECTIVE_C=1 ${FEATURE_DEFINES_WITH_SPACE_SEPARATOR}")
set(ADDITIONAL_BINDINGS_DEPENDENCIES
    ${WINDOW_CONSTRUCTORS_FILE}
    ${WORKERGLOBALSCOPE_CONSTRUCTORS_FILE}
    ${DEDICATEDWORKERGLOBALSCOPE_CONSTRUCTORS_FILE}
)

set(WebCore_USER_AGENT_SCRIPTS
    ${WebCore_DERIVED_SOURCES_DIR}/ModernMediaControls.js
    ${WEBCORE_DIR}/Modules/modern-media-controls/media/YouTubeCaptionQuirk.js
    ${WEBCORE_DIR}/Modules/modern-media-controls/media/CNNCaptionQuirk.js
)

# Listed as a framework so WEBKIT_LIBRARY() skips PAL, which WebCore already
# contains, instead of linking a second copy of it into WebCoreTestSupport.
list(APPEND WebCoreTestSupport_FRAMEWORKS WebCore)
list(APPEND WebCoreTestSupport_LIBRARIES PRIVATE ${IOKIT_LIBRARY})
list(APPEND WebCoreTestSupport_PRIVATE_HEADERS
    testing/cocoa/CocoaColorSerialization.h
    testing/cocoa/WebArchiveDumpSupport.h
)
list(APPEND WebCoreTestSupport_SOURCES
    testing/Internals.mm
    testing/MockApplePaySetupFeature.cpp
    testing/MockContentFilter.cpp
    testing/MockContentFilterSettings.cpp
    testing/MockMediaSessionCoordinator.cpp
    testing/MockPaymentCoordinator.cpp
    testing/MockPreviewLoaderClient.cpp
    testing/ServiceWorkerInternals.mm

    testing/cocoa/CocoaColorSerialization.mm
    testing/cocoa/WebArchiveDumpSupport.mm
)
list(APPEND WebCoreTestSupport_IDL_FILES
    testing/MockPaymentAddress.idl
    testing/MockPaymentContactFields.idl
    testing/MockPaymentCoordinator.idl
    testing/MockPaymentError.idl
)

if (NOT EXISTS ${CMAKE_BINARY_DIR}/WebCore/WebKitAvailability.h)
    file(COPY platform/cocoa/WebKitAvailability.h DESTINATION ${CMAKE_BINARY_DIR}/WebCore)
endif ()

# Mac-only headers referenced from shared PLATFORM(COCOA) code in WebKit.
list(APPEND WebCore_PRIVATE_FRAMEWORK_HEADERS
    accessibility/mac/WebAccessibilityObjectWrapperMac.h

    editing/mac/TextUndoInsertionMarkupMac.h
    editing/mac/UniversalAccessZoom.h

    platform/gamepad/mac/HIDGamepadProvider.h
    platform/gamepad/mac/MultiGamepadProvider.h

    platform/graphics/mac/ColorMac.h

    platform/mac/LegacyNSPasteboardTypes.h
    platform/mac/NSScrollerImpDetails.h
    platform/mac/PasteboardWriter.h
    platform/mac/PlatformEventFactoryMac.h
    platform/mac/PlaybackSessionInterfaceMac.h
    platform/mac/ScrollbarThemeMac.h
    platform/mac/VideoPresentationInterfaceMac.h
    platform/mac/WebCoreFullScreenWindow.h
    platform/mac/WebCoreNSFontManagerExtras.h
    platform/mac/WebCoreView.h

    page/mac/CorrectionIndicator.h

    page/scrolling/mac/ScrollerMac.h
    page/scrolling/mac/ScrollerPairMac.h
    page/scrolling/mac/ScrollingCoordinatorMac.h
    page/scrolling/mac/ScrollingTreeFrameScrollingNodeMac.h
    page/scrolling/mac/ScrollingTreeOverflowScrollingNodeMac.h
    page/scrolling/mac/ScrollingTreePluginScrollingNodeMac.h
    page/scrolling/mac/ScrollingTreeScrollingNodeDelegateMac.h

    platform/audio/cocoa/PitchShiftAudioUnit.h

    platform/audio/mac/SharedRoutingArbitrator.h

    platform/gamepad/mac/HIDGamepad.h
    platform/gamepad/mac/HIDGamepadElement.h

    platform/graphics/avfoundation/FormatDescriptionUtilities.h

    platform/graphics/mac/AppKitControlSystemImage.h
    platform/graphics/mac/ScrollbarTrackCornerSystemImageMac.h

    platform/mac/DataDetectorHighlight.h
    platform/mac/HIDDevice.h
    platform/mac/HIDElement.h
    platform/mac/LocalDefaultSystemAppearance.h
    platform/mac/PowerObserverMac.h
    platform/mac/RevealUtilities.h
    platform/mac/WebCoreFullScreenPlaceholderView.h
    platform/mac/WebPlaybackControlsManager.h

    rendering/mac/RenderThemeMac.h
)

# Used to substitute placeholders in Info.plist.
set(BUNDLE_VERSION "${MACOSX_FRAMEWORK_BUNDLE_VERSION}")
set(SHORT_VERSION_STRING "${MACOSX_FRAMEWORK_SHORT_VERSION_STRING}")
set(PRODUCT_NAME "WebCore")
set(PRODUCT_BUNDLE_IDENTIFIER "com.apple.WebCore")

WEBKIT_PROCESS_INFO_PLIST(${WEBCORE_DIR}/Info.plist ${CMAKE_CURRENT_BINARY_DIR}/WebCore-Info.plist TARGET WebCore)

if (WEBKIT_SDK_IS_MACOS)

set(WebCore_RESOURCES_DIR "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/WebCore.framework/Versions/A/Resources")
set(WebCore_LOCALIZED_RESOURCES_DIR "${WebCore_RESOURCES_DIR}/en.lproj")
set(WebCore_LOCALIZED_RESOURCES
    ${WEBCORE_DIR}/en.lproj/Localizable.stringsdict
    ${WEBCORE_DIR}/en.lproj/modern-media-controls-localized-strings.js
)

# Localizable.strings for copyLocalizedString(), with the WebKitAdditions strings
# appended, like Xcode's "Concatenate and Copy Localizable.strings" build phase.
set(WebCore_LOCALIZABLE_STRINGS ${WEBCORE_DIR}/en.lproj/Localizable.strings)
if (USE_APPLE_INTERNAL_SDK)
    set(_localizable_additions ${WebCore_DERIVED_SOURCES_DIR}/LocalizableAdditions.strings.out)
    add_custom_command(
        OUTPUT ${_localizable_additions}
        MAIN_DEPENDENCY ${WEBCORE_DIR}/preprocess-localizable-strings.pl
        DEPENDS
            ${WEBCORE_DIR}/bindings/scripts/preprocessor.pm
            ${WebKitAdditions_HEADERS_DIR}/LocalizableAdditions.strings.txt
            ${WEBKITADDITIONS_HEADERS_DEPENDENCIES}
            ${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE}
        COMMAND ${PERL_EXECUTABLE} ${WEBCORE_DIR}/preprocess-localizable-strings.pl
            --defines "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR}" --defines-file ${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE}
            ${_localizable_additions} ${WebKitAdditions_HEADERS_DIR}/LocalizableAdditions.strings.txt
        VERBATIM)
    list(APPEND WebCore_LOCALIZABLE_STRINGS ${_localizable_additions})
endif ()
add_custom_command(
    OUTPUT ${WebCore_LOCALIZED_RESOURCES_DIR}/Localizable.strings
    DEPENDS ${WebCore_LOCALIZABLE_STRINGS}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${WebCore_LOCALIZED_RESOURCES_DIR}
    COMMAND ${CMAKE_COMMAND} -E cat ${WebCore_LOCALIZABLE_STRINGS} > ${WebCore_LOCALIZED_RESOURCES_DIR}/Localizable.strings
    VERBATIM)
add_custom_target(WebCore_CopyLocalizableStrings DEPENDS ${WebCore_LOCALIZED_RESOURCES_DIR}/Localizable.strings)
add_dependencies(WebCore WebCore_CopyLocalizableStrings)
WEBKIT_ADD_CODE_SIGN_INPUTS(WebCore ${WebCore_LOCALIZED_RESOURCES_DIR}/Localizable.strings)

# Copy the proper resources over, mirroring Xcode's Resources build phase.
# Listed explicitly (rather than globbed) so null builds stay clean.
set(WebCore_BUNDLE_RESOURCES
    ${WEBCORE_DIR}/Resources/ContentFilterBlockedPage.html
    ${WEBCORE_DIR}/Resources/ListButtonArrow.png
    ${WEBCORE_DIR}/Resources/ListButtonArrow@2x.png
    ${WEBCORE_DIR}/Resources/copyCursor.png
    ${WEBCORE_DIR}/Resources/deleteButtonPressed.tiff
    ${WEBCORE_DIR}/Resources/linearSRGB.icc
    ${WEBCORE_DIR}/Resources/missingImage.png
    ${WEBCORE_DIR}/Resources/missingImage@2x.png
    ${WEBCORE_DIR}/Resources/missingImage@3x.png
    ${WEBCORE_DIR}/Resources/modelDefaultDiffuseData
    ${WEBCORE_DIR}/Resources/modelDefaultSpecularData
    ${WEBCORE_DIR}/Resources/moveCursor.png
    ${WEBCORE_DIR}/Resources/northEastSouthWestResizeCursor.png
    ${WEBCORE_DIR}/Resources/northSouthResizeCursor.png
    ${WEBCORE_DIR}/Resources/northWestSouthEastResizeCursor.png
    ${WEBCORE_DIR}/Resources/nullPlugin.png
    ${WEBCORE_DIR}/Resources/nullPlugin@2x.png
    ${WEBCORE_DIR}/Resources/panIcon.png
    ${WEBCORE_DIR}/Resources/textAreaResizeCorner.png
    ${WEBCORE_DIR}/Resources/textAreaResizeCorner@2x.png
    ${WEBCORE_DIR}/page/QuirkTable.json
)

# Modern media controls button icons. RenderThemeCocoa::mediaControlsImageDataForIconNameAndType
# loads these at runtime from WebCore.framework/Resources/modern-media-controls/images/<name>.<type>;
# without them every media-control button loads an empty blob and logs "Button failed to load".
# The platform's variants are copied flat (no platform subdirectory), matching the bundle lookup.
# Listed explicitly (rather than globbed) so null builds stay clean.
if (WEBKIT_SDK_IS_MACCATALYST)
set(WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR ${WEBCORE_DIR}/Modules/modern-media-controls/images/iOS)
set(WebCore_MODERN_MEDIA_CONTROLS_IMAGES
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Airplay.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Ellipsis.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/EnterFullscreen.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/ExitFullscreen.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/MediaSelector.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Overflow.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Pause.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/PipIn.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Play.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipBack10.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipBack15.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipForward10.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipForward15.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume0-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume0.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume1-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume1.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume2-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume2.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume3-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume3.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/VolumeMuted-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/VolumeMuted.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/X.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/airplay-placard@1x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/airplay-placard@2x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/airplay-placard@3x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/invalid-placard@1x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/invalid-placard@2x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/invalid-placard@3x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/pip-placard@1x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/pip-placard@2x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/pip-placard@3x.png
)
else ()
set(WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR ${WEBCORE_DIR}/Modules/modern-media-controls/images/macOS)
set(WebCore_MODERN_MEDIA_CONTROLS_IMAGES
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Airplay-fullscreen.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Airplay.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Ellipsis.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/EnterFullscreen.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/ExitFullscreen.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Forward.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/MediaSelector-fullscreen.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/MediaSelector.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Overflow.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Pause.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/PipIn-fullscreen.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/PipIn.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Play.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Rewind.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipBack10.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipBack15.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipForward10.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/SkipForward15.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume0-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume0.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume1-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume1.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume2-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume2.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume3-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/Volume3.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/VolumeMuted-RTL.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/VolumeMuted.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/X.svg
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/airplay-placard@1x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/airplay-placard@2x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/invalid-placard@1x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/invalid-placard@2x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/pip-placard@1x.png
    ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES_DIR}/pip-placard@2x.png
)
endif ()
file(MAKE_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/WebCore.framework/Versions/A/Resources/modern-media-controls/images")
WEBKIT_COPY_FILES(WebCore_CopyModernMediaControlsImages
    DESTINATION "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/WebCore.framework/Versions/A/Resources/modern-media-controls/images"
    FILES ${WebCore_MODERN_MEDIA_CONTROLS_IMAGES}
    FLATTENED NO_SYMLINK)
add_dependencies(WebCore WebCore_CopyModernMediaControlsImages)

if (WEBKIT_PLATFORM_MAC)
    add_compile_options(
        "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:-iframework${APPLICATIONSERVICES_LIBRARY}/Versions/Current/Frameworks>"
        "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:-iframework${AVFOUNDATION_LIBRARY}/Versions/Current/Frameworks>"
        "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:-iframework${CARBON_LIBRARY}/Versions/Current/Frameworks>"
        "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:-iframework${CORESERVICES_LIBRARY}/Versions/Current/Frameworks>"
        "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:-iframework${QUARTZ_LIBRARY}/Frameworks>"
    )

    list(APPEND WebCore_USER_AGENT_STYLE_SHEETS
        ${WEBCORE_DIR}/html/shadow/mac/imageControlsMac.css
    )
endif ()

else ()

set(_wc_fw "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/WebCore.framework")
set(WebCore_RESOURCES_DIR "${_wc_fw}")
# Copy the resources and module maps with STAMP, since iOS revisions before Bug 333346 write them outside ninja.
set(_wc_copy_stamp STAMP)
if (WEBKIT_SDK_IS_WATCHOS)
    set(_wc_media_controls_images watchOS)
else ()
    set(_wc_media_controls_images iOS)
endif ()

set(WebCore_LOCALIZED_RESOURCES
    ${WEBCORE_DIR}/en.lproj/Localizable.strings
    ${WEBCORE_DIR}/en.lproj/Localizable.stringsdict
    ${WEBCORE_DIR}/en.lproj/modern-media-controls-localized-strings.js
)

set(WebCore_BUNDLE_RESOURCES
    ${WEBCORE_DIR}/Resources/ContentFilterBlockedPage.html
    ${WEBCORE_DIR}/Resources/linearSRGB.icc
    ${WEBCORE_DIR}/Resources/ListButtonArrow.png
    ${WEBCORE_DIR}/Resources/ListButtonArrow@2x.png
    ${WEBCORE_DIR}/Resources/missingImage.png
    ${WEBCORE_DIR}/Resources/missingImage@2x.png
    ${WEBCORE_DIR}/Resources/missingImage@3x.png
    ${WEBCORE_DIR}/Resources/modelDefaultDiffuseData
    ${WEBCORE_DIR}/Resources/modelDefaultSpecularData
    ${WEBCORE_DIR}/Resources/textAreaResizeCorner.png
    ${WEBCORE_DIR}/Resources/textAreaResizeCorner@2x.png
    ${WEBCORE_DIR}/page/QuirkTable.json
)

# The controls load their images from images/, which Xcode populates with this platform's set.
WEBKIT_COPY_DIRECTORY(WebCore_CopyModernMediaControlsImages
    SOURCE "${WEBCORE_DIR}/Modules/modern-media-controls/images/${_wc_media_controls_images}"
    DESTINATION "${_wc_fw}/modern-media-controls/images")
add_dependencies(WebCore WebCore_CopyModernMediaControlsImages)
# Remove the scripts and styles that earlier builds copied beside the images, and copy the images again to re-sign WebCore.
file(GLOB _wc_stale_media_controls LIST_DIRECTORIES true "${_wc_fw}/modern-media-controls/*") # NOLINT(command/glob)
list(REMOVE_ITEM _wc_stale_media_controls "${_wc_fw}/modern-media-controls/images")
if (_wc_stale_media_controls)
    file(REMOVE_RECURSE ${_wc_stale_media_controls} "${CMAKE_CURRENT_BINARY_DIR}/WebCore_CopyModernMediaControlsImages.stamp")
endif ()
unset(_wc_stale_media_controls)

add_custom_command(TARGET WebCore POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_wc_fw}/Resources"
    COMMENT "Removing WebCore.framework/Resources (flat iOS layout)")

endif ()

# The Swift Clang importer finds WebCore and WebCore_Private as modules via -F only with these in the bundle.
if (SWIFT_REQUIRED OR NOT WEBKIT_SDK_IS_MACOS)
    # WebCore_Private's header list gets every header its headers include read from the installed PrivateHeaders.
    set(_wc_private_modulemap "${CMAKE_BINARY_DIR}/WebCore/Modules/module.private.modulemap")
    add_custom_command(OUTPUT "${_wc_private_modulemap}"
        COMMAND ${Python_EXECUTABLE} "${WEBCORE_DIR}/Scripts/generate-private-modulemap.py"
            "${WEBCORE_DIR}/WebCore_Private.modulemap" "${WebCore_PRIVATE_HEADERS_DIR}" "${_wc_private_modulemap}"
            --depfile "${_wc_private_modulemap}.d"
        DEPENDS "${WEBCORE_DIR}/Scripts/generate-private-modulemap.py" "${WEBCORE_DIR}/WebCore_Private.modulemap"
            "${WebCore_PRIVATE_HEADERS_DIR}/WorkAround173516139.h" WebCore_CopyPrivateHeaders
        DEPFILE "${_wc_private_modulemap}.d"
        COMMENT "Generating WebCore's module.private.modulemap"
        VERBATIM)
    WEBKIT_COPY_MODULE_MAPS(WebCore_CopyModules
        "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/WebCore.framework/${WEBKIT_FRAMEWORK_VERSION_PATH}Modules"
        PUBLIC "${WEBCORE_DIR}/WebCore.modulemap"
        PRIVATE "${_wc_private_modulemap}"
        ${_wc_copy_stamp})
    add_dependencies(WebCore WebCore_CopyModules)
endif ()

WEBKIT_COPY_FILES(WebCore_CopyLocalizedResources
    DESTINATION "${WebCore_RESOURCES_DIR}/en.lproj"
    FILES ${WebCore_LOCALIZED_RESOURCES}
    FLATTENED NO_SYMLINK ${_wc_copy_stamp})
add_dependencies(WebCore WebCore_CopyLocalizedResources)

WEBKIT_COPY_FILES(WebCore_CopyBundleResources
    DESTINATION "${WebCore_RESOURCES_DIR}"
    FILES ${WebCore_BUNDLE_RESOURCES}
    FLATTENED NO_SYMLINK ${_wc_copy_stamp})
add_dependencies(WebCore WebCore_CopyBundleResources)

WEBKIT_COPY_FILES(WebCore_CopyAudioResources
    DESTINATION "${WebCore_RESOURCES_DIR}/audio"
    FILES ${WEBCORE_DIR}/platform/audio/resources/Composite.wav
    FLATTENED NO_SYMLINK ${_wc_copy_stamp})
add_dependencies(WebCore WebCore_CopyAudioResources)
unset(_wc_copy_stamp)

if (WEBKIT_SDK_IS_IOS_FAMILY)

set_source_files_properties(
    ${WEBCORE_DIR}/platform/ios/wak/WAKAppKitStubs.mm
    ${WEBCORE_DIR}/platform/ios/wak/WAKClipView.mm
    ${WEBCORE_DIR}/platform/ios/wak/WAKResponder.mm
    PROPERTIES COMPILE_FLAGS -fno-objc-arc
)

list(APPEND WebCore_PRIVATE_FRAMEWORK_HEADERS
    platform/audio/ios/MediaDeviceRouteController.h
    platform/audio/ios/MediaDeviceRouteLoadURLResult.h

    platform/ios/wak/WAKView.h
)

list(APPEND WebCoreTestSupport_PRIVATE_INCLUDE_DIRECTORIES "${WEBCORE_DIR}/testing/cocoa")
list(APPEND WebCoreTestSupport_SOURCES
    testing/MockMediaDeviceRoute.mm
    testing/MockMediaDeviceRouteController.mm

    testing/cocoa/WebMockMediaDeviceRoute.mm
)

endif ()

# CSS codegen scripts only see command-line defines, not PlatformHave.h.
# Bare names only (no =1). FIXME: HAVE_CORE_MATERIAL should be gated for Mac
# in PlatformHave.h. https://bugs.webkit.org/show_bug.cgi?id=312061
if (WEBKIT_PLATFORM_MAC)
    set(CSS_VALUE_PLATFORM_DEFINES "WTF_PLATFORM_MAC WTF_PLATFORM_COCOA ENABLE_APPLE_PAY_NEW_BUTTON_TYPES HAVE_CORE_MATERIAL HAVE_MATERIAL_HOSTING")
elseif (WEBKIT_SDK_IS_MACCATALYST)
    set(CSS_VALUE_PLATFORM_DEFINES "WTF_PLATFORM_MACCATALYST WTF_PLATFORM_IOS_FAMILY WTF_PLATFORM_COCOA HAVE_CORE_MATERIAL HAVE_MATERIAL_HOSTING")
else ()
    set(CSS_VALUE_PLATFORM_DEFINES "WTF_PLATFORM_IOS WTF_PLATFORM_IOS_FAMILY WTF_PLATFORM_COCOA ENABLE_APPLE_PAY_NEW_BUTTON_TYPES HAVE_CORE_MATERIAL HAVE_MATERIAL_HOSTING")
endif ()

WEBKIT_COPY_FILES(WebCore_CopyScripts
    DESTINATION ${WebCore_PRIVATE_HEADERS_DIR}/Scripts
    FILES
        ${WEBCORE_DIR}/Scripts/DumpEditingHistory.js
        ${WEBCORE_DIR}/Scripts/EditingHistoryUtil.js
        ${WEBCORE_DIR}/Scripts/LocalizableStrings.pm
        ${WEBCORE_DIR}/Scripts/extract-localizable-strings.pl
    FLATTENED)
add_dependencies(WebCore WebCore_CopyScripts)

WEBKIT_CREATE_FRAMEWORKS_DIRECTORY(WebCore)


# Headers that Xcode builds leave out of WebCore.framework, which the header map still resolves.
set(WebCore_PRIVATE_HEADERS
    ${WebCore_DERIVED_SOURCES_DIR}/MathMLNames.h

    Modules/device-posture/DevicePosture.h
    Modules/device-posture/NavigatorDevicePosture.h

    Modules/mediasession/MediaSessionArtworkSizing.h

    Modules/url-pattern/URLPatternResult.h

    dom/TouchEvent.h

    platform/cocoa/SerializedPlatformDataCueCocoa.h

    platform/graphics/FloatPlane3D.h
    platform/graphics/FloatPolygon3D.h
    platform/graphics/ImageBackingStore.h
    platform/graphics/Polygon4D.h

    platform/graphics/egl/GraphicsContextGLEGL.h

    platform/graphics/mac/GraphicsChecksMac.h

    platform/mediastream/libwebrtc/LibWebRTCAudioModule.h

    platform/xr/XRAnchorIdentifier.h

    rendering/shapes/PathLayoutShape.h

    style/values/color/StyleKeywordColor.h

    testing/js/WebCoreTestSupport.h
)
list(REMOVE_ITEM WebCore_PRIVATE_FRAMEWORK_HEADERS ${WebCore_PRIVATE_HEADERS})
