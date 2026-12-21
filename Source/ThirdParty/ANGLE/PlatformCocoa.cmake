find_library(COREGRAPHICS_LIBRARY CoreGraphics)
find_library(FOUNDATION_LIBRARY Foundation)
find_library(IOSURFACE_LIBRARY IOSurface)
find_library(METAL_LIBRARY Metal)
if (NOT TARGET ZLIB::ZLIB)
    find_package(ZLIB REQUIRED)
endif ()

list(APPEND ANGLE_SOURCES
    ${metal_backend_sources}

    ${angle_translator_lib_msl_sources}

    ${libangle_mac_sources}
    ${libangle_gpu_info_util_sources}
)

list(APPEND ANGLE_DEFINITIONS
    ANGLE_ENABLE_METAL
    ANGLE_ENABLE_METAL_OWNERSHIP_IDENTITY
)

if (WEBKIT_SDK_IS_XROS)
    list(APPEND ANGLE_DEFINITIONS
        ANGLE_WEBKIT_EXPLICIT_RESOLVE_TARGET_ENABLED=1
    )
endif ()

# Compile the internal Metal shaders into a metallib at build time, like the
# ANGLEMetalLib target of the Xcode build. Otherwise DisplayMtl compiles their
# source when the EGL display initializes, which takes seconds with a cold
# Metal shader cache. Since Xcode 26 the Metal toolchain is a separate
# component, so fall back to the runtime compilation when it is not installed.
execute_process(
    COMMAND xcrun -sdk ${CMAKE_OSX_SYSROOT} metal --version
    RESULT_VARIABLE _angle_metal_toolchain_result
    OUTPUT_QUIET
    ERROR_QUIET
)
if (_angle_metal_toolchain_result EQUAL 0)
    set(_angle_metal_shaders_dir "${CMAKE_CURRENT_BINARY_DIR}/metal")
    set(_angle_metal_shaders_source "${CMAKE_CURRENT_SOURCE_DIR}/src/libANGLE/renderer/metal/shaders/mtl_internal_shaders_autogen.metal")
    set(_angle_metal_shaders_air "${_angle_metal_shaders_dir}/mtl_internal_shaders_autogen.air")
    set(_angle_metal_shaders_metallib "${_angle_metal_shaders_dir}/mtl_internal_shaders_autogen.metallib")
    set(_angle_metal_shaders_header "${_angle_metal_shaders_dir}/mtl_internal_shaders_metallib.h")

    add_custom_command(
        OUTPUT ${_angle_metal_shaders_air}
        MAIN_DEPENDENCY ${_angle_metal_shaders_source}
        COMMAND xcrun -sdk ${CMAKE_OSX_SYSROOT} metal -c ${WEBKIT_SDK_MIN_VERSION_FLAG} -ffast-math
            ${_angle_metal_shaders_source} -o ${_angle_metal_shaders_air}
        COMMENT "Compiling ANGLE internal Metal shaders"
        VERBATIM
    )
    add_custom_command(
        OUTPUT ${_angle_metal_shaders_metallib}
        DEPENDS ${_angle_metal_shaders_air}
        COMMAND xcrun -sdk ${CMAKE_OSX_SYSROOT} metallib ${_angle_metal_shaders_air} -o ${_angle_metal_shaders_metallib}
        VERBATIM
    )
    add_custom_command(
        OUTPUT ${_angle_metal_shaders_header}
        DEPENDS ${_angle_metal_shaders_metallib} ${CMAKE_CURRENT_SOURCE_DIR}/src/libANGLE/renderer/metal/shaders/embed_in_header.py
        COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/src/libANGLE/renderer/metal/shaders/embed_in_header.py
            --source ${_angle_metal_shaders_metallib}
            --variable-name gDefaultMetallib
            --header ${_angle_metal_shaders_header}
        VERBATIM
    )

    add_custom_target(ANGLEMetalShaders DEPENDS ${_angle_metal_shaders_header})

    set_source_files_properties(src/libANGLE/renderer/metal/DisplayMtl.mm PROPERTIES
        COMPILE_DEFINITIONS ANGLE_METAL_HAS_PREBUILT_INTERNAL_SHADERS
        INCLUDE_DIRECTORIES ${_angle_metal_shaders_dir}
        OBJECT_DEPENDS ${_angle_metal_shaders_header}
    )
else ()
    message(WARNING "The Metal toolchain is not installed, so ANGLE compiles its internal Metal shaders at runtime. "
        "Install it with: xcodebuild -downloadComponent MetalToolchain")
endif ()

list(APPEND ANGLEGLESv2_LIBRARIES
    ${COREGRAPHICS_LIBRARY}
    ${FOUNDATION_LIBRARY}
    ${IOSURFACE_LIBRARY}
    ${METAL_LIBRARY}
)


if (WEBKIT_SDK_IS_MACOS)
    find_library(IOKIT_LIBRARY IOKit)
    if (WEBKIT_PLATFORM_MAC)
        find_library(QUARTZ_LIBRARY Quartz)
    else ()
        find_library(QUARTZ_LIBRARY QuartzCore)
    endif ()

    list(APPEND ANGLE_SOURCES
        ${libangle_gpu_info_util_mac_sources}
    )

    list(APPEND ANGLEGLESv2_LIBRARIES
        ${IOKIT_LIBRARY}
        ${QUARTZ_LIBRARY}
    )
else ()
    find_library(QUARTZCORE_LIBRARY QuartzCore)

    list(REMOVE_ITEM ANGLE_SOURCES
        src/common/gl/cgl/FunctionsCGL.cpp
        src/common/gl/cgl/FunctionsCGL.h
        src/common/system_utils_mac.cpp
    )

    list(APPEND ANGLE_SOURCES
        ${libangle_gpu_info_util_ios_sources}
        src/libANGLE/renderer/driver_utils_ios.mm
    )

    list(APPEND ANGLEGLESv2_LIBRARIES
        ${QUARTZCORE_LIBRARY}
    )
endif ()
