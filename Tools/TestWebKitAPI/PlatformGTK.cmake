set(TESTWEBKITAPI_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/TestWebKitAPI")

file(REMOVE_RECURSE ${TESTWEBKITAPI_RUNTIME_OUTPUT_DIRECTORY})
file(MAKE_DIRECTORY ${TESTWEBKITAPI_RUNTIME_OUTPUT_DIRECTORY})

add_custom_target(TestWebKitAPI-forwarding-headers
    COMMAND ${PERL_EXECUTABLE} ${WEBKIT_DIR}/Scripts/generate-forwarding-headers.pl --include-path ${TESTWEBKITAPI_DIR} --output ${FORWARDING_HEADERS_DIR} --platform gtk --platform soup
    DEPENDS WebKit-forwarding-headers
)

list(APPEND TestWebKit_DEPENDENCIES TestWebKitAPI-forwarding-headers)
add_dependencies(TestWebKitAPIInjectedBundle TestWebKitAPI-forwarding-headers)
add_dependencies(WebKitGLibAPITestsCore TestWebKitAPI-forwarding-headers)
target_compile_definitions(TestConfigFile PRIVATE CONFIG_SUBDIR="webkit${WEBKITGTK_API_INFIX}gtk-${WEBKITGTK_API_VERSION}")

# TestWTF
list(APPEND TestWTF_SOURCES
    Tests/WTF/glib/ActivityObserver.cpp
    Tests/WTF/glib/FilePathWatcher.cpp
    Tests/WTF/glib/GMallocString.cpp
    Tests/WTF/glib/GRefPtr.cpp
    Tests/WTF/glib/GUniquePtr.cpp
    Tests/WTF/glib/GWeakPtr.cpp
    Tests/WTF/glib/SysprofAnnotator.cpp
    Tests/WTF/glib/TimeZoneGLib.cpp
    Tests/WTF/glib/WorkQueueGLib.cpp

    Tests/WTF/unix/LanguageUnix.cpp

    generic/main.cpp
)

list(APPEND TestWTF_LIBRARIES
    GLib::GLib
)

# TestJavaScriptCore
list(APPEND TestJavaScriptCore_SOURCES
    generic/main.cpp
)

list(APPEND TestJavaScriptCore_LIBRARIES
    GLib::GLib
)

# TestWebCore
list(APPEND TestWebCore_SOURCES
    Tests/WebCore/ImageDecoderTests.cpp

    Tests/WebCore/glib/BitmapTexturePool.cpp
    Tests/WebCore/glib/CoordinatedPlatformLayerOffscreenCanvasContents.cpp
    Tests/WebCore/glib/CoordinatedPlatformLayerRenderingUpdate.cpp
    Tests/WebCore/glib/CoordinatedPlatformLayerScrollingPosition.cpp
    Tests/WebCore/glib/CoordinatedTileBuffer.cpp
    Tests/WebCore/glib/Damage.cpp
    Tests/WebCore/glib/GraphicsContextGLCoordinated.cpp
    Tests/WebCore/glib/RunLoopObserver.cpp
    Tests/WebCore/glib/SkiaBackingStore.cpp
    Tests/WebCore/glib/SkiaCompositingLayerDamage.cpp
    Tests/WebCore/glib/UserAgentQuirks.cpp
    Tests/WebCore/glib/VulkanDMABuf.cpp
    Tests/WebCore/glib/VulkanDevice.cpp
    Tests/WebCore/glib/VulkanHandles.cpp
    Tests/WebCore/glib/VulkanStructure.cpp

    Tests/WebCore/gstreamer/GStreamerTest.cpp
    Tests/WebCore/gstreamer/GstElementHarness.cpp
    Tests/WebCore/gstreamer/GstMappedBuffer.cpp

    generic/main.cpp
)

list(APPEND TestWebCore_SYSTEM_INCLUDE_DIRECTORIES
    ${GSTREAMER_INCLUDE_DIRS}
    ${GSTREAMER_AUDIO_INCLUDE_DIRS}
    ${GSTREAMER_PBUTILS_INCLUDE_DIRS}
    ${GSTREAMER_VIDEO_INCLUDE_DIRS}
)

list(APPEND TestWebCore_LIBRARIES
    GLib::GLib
)

if (USE_VULKAN)
    list(APPEND TestWebCore_LIBRARIES volk::volk_headers)
endif ()

# TestWebKit
list(APPEND TestWebKit_SOURCES
    Tests/WebKit/WKPage/glib/PendingTouchAndWheelEventCallbacks.cpp

    gtk/PlatformUtilitiesGtk.cpp
    gtk/PlatformWebViewGtk.cpp
    gtk/main.cpp
)

list(APPEND TestWebKit_PRIVATE_INCLUDE_DIRECTORIES
    "${CMAKE_SOURCE_DIR}/Source"
    ${WebKitGTK_FRAMEWORK_HEADERS_DIR}
)

list(APPEND TestWebKit_LIBRARIES
    GTK::GTK
)

# TestWebKitAPIBase
target_include_directories(TestWebKitAPIBase PRIVATE "${CMAKE_SOURCE_DIR}/Source")

# TestWebKitAPIInjectedBundle
target_sources(TestWebKitAPIInjectedBundle PRIVATE
    gtk/PlatformUtilitiesGtk.cpp
)
target_include_directories(TestWebKitAPIInjectedBundle PRIVATE
    "${CMAKE_SOURCE_DIR}/Source"
)

# TestJSC
set(TestJSC_SOURCES
    Tests/JavaScriptCore/glib/TestJSC.cpp
)

set(TestJSC_PRIVATE_INCLUDE_DIRECTORIES
    ${CMAKE_BINARY_DIR}
    ${TESTWEBKITAPI_DIR}
    "${JavaScriptCoreGLib_DERIVED_SOURCES_DIR}/jsc"
)

set(TestJSC_LIBRARIES
    WebKit::JavaScriptCore
)

set(TestJSC_DEFINITIONS
    WEBKIT_SRC_DIR="${CMAKE_SOURCE_DIR}"
)

WEBKIT_EXECUTABLE_DECLARE(TestJSC)
WEBKIT_TEST(TestJSC)
