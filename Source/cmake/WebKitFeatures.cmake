# The settings in this file are the WebKit project default values, and
# are recommended for most ports. Ports can override these settings in
# Options*.cmake, but should do so only if there is strong reason to
# deviate from the defaults of the WebKit project (e.g. if the feature
# requires platform-specific implementation that does not exist).

set(_WEBKIT_AVAILABLE_OPTIONS "")

set(PUBLIC YES)
set(PRIVATE NO)

macro(_ENSURE_OPTION_MODIFICATION_IS_ALLOWED)
    if (NOT _SETTING_WEBKIT_OPTIONS)
        message(FATAL_ERROR "Options must be set between WEBKIT_OPTION_BEGIN and WEBKIT_OPTION_END")
    endif ()
endmacro()

macro(_ENSURE_IS_WEBKIT_OPTION _name)
    list(FIND _WEBKIT_AVAILABLE_OPTIONS ${_name} ${_name}_OPTION_INDEX)
    if (${_name}_OPTION_INDEX EQUAL -1)
        message(FATAL_ERROR "${_name} is not a valid WebKit option")
    endif ()
endmacro()

macro(WEBKIT_OPTION_DEFINE _name _description _public _initial_value)
    _ENSURE_OPTION_MODIFICATION_IS_ALLOWED()

    set(_WEBKIT_AVAILABLE_OPTIONS_DESCRIPTION_${_name} ${_description})
    set(_WEBKIT_AVAILABLE_OPTIONS_IS_PUBLIC_${_name} ${_public})
    set(_WEBKIT_AVAILABLE_OPTIONS_INITIAL_VALUE_${_name} ${_initial_value})
    set(_WEBKIT_AVAILABLE_OPTIONS_${_name}_CONFLICTS "")
    set(_WEBKIT_AVAILABLE_OPTIONS_${_name}_DEPENDENCIES "")
    list(APPEND _WEBKIT_AVAILABLE_OPTIONS ${_name})

    EXPOSE_VARIABLE_TO_BUILD(${_name})
endmacro()

macro(WEBKIT_OPTION_DEFAULT_PORT_VALUE _name _public _value)
    _ENSURE_OPTION_MODIFICATION_IS_ALLOWED()
    _ENSURE_IS_WEBKIT_OPTION(${_name})

    set(_WEBKIT_AVAILABLE_OPTIONS_IS_PUBLIC_${_name} ${_public})
    set(_WEBKIT_AVAILABLE_OPTIONS_INITIAL_VALUE_${_name} ${_value})
endmacro()

# Retires options whose value wtf/Platform.h owns on this port. Dropping them
# from the option list keeps cmakeconfig.h from overriding Platform.h and keeps
# them out of FEATURE_DEFINES; the generators get them from the build-time
# --defines-file instead. Bug 312033. WEBKIT_PROBE_PLATFORM_H() later sets each
# one to the value Platform.h gives it, for the CMake code that reads them.
macro(WEBKIT_OPTION_OWNED_BY_PLATFORM_H)
    _ENSURE_OPTION_MODIFICATION_IS_ALLOWED()

    foreach (_platform_h_owned_name ${ARGN})
        _ENSURE_IS_WEBKIT_OPTION(${_platform_h_owned_name})

        # Drop any cached value, keeping it for WEBKIT_PROBE_PLATFORM_H() to check. An entry
        # with the option's description was written by option() before the option was retired;
        # any other entry came from -D, a preset or -C.
        if (DEFINED CACHE{${_platform_h_owned_name}})
            set(_WEBKIT_PLATFORM_H_DROPPED_CACHE_${_platform_h_owned_name} "$CACHE{${_platform_h_owned_name}}")
            get_property(_platform_h_owned_help CACHE ${_platform_h_owned_name} PROPERTY HELPSTRING)
            if (_platform_h_owned_help STREQUAL "${_WEBKIT_AVAILABLE_OPTIONS_DESCRIPTION_${_platform_h_owned_name}}")
                set(_WEBKIT_PLATFORM_H_DROPPED_CACHE_IS_STALE_${_platform_h_owned_name} TRUE)
            endif ()
            unset(_platform_h_owned_help)
        endif ()
        unset(${_platform_h_owned_name} CACHE)
        unset(${_platform_h_owned_name})

        list(REMOVE_ITEM _WEBKIT_AVAILABLE_OPTIONS ${_platform_h_owned_name})
        list(REMOVE_ITEM _WEBKIT_CONFIG_FILE_VARIABLES ${_platform_h_owned_name})
        list(APPEND _WEBKIT_PLATFORM_H_OWNED_OPTIONS ${_platform_h_owned_name})
    endforeach ()
endmacro()

# Preprocesses wtf/Platform.h at configure time, the way this build's C-family
# compiles will see it. Sets each option retired by WEBKIT_OPTION_OWNED_BY_PLATFORM_H
# to ON or OFF, and WEBKIT_PLATFORM_H_<NAME> to 0 or 1 for every HAVE_, USE_ and
# ENABLE_ macro. Call it once the options and the SDK search paths are final.
# CMake code may read the retired options but not set them, a -D value that
# differs from Platform.h's is an error, and the build fails if a value CMake
# read no longer matches what the compiler sees.
macro(WEBKIT_PROBE_PLATFORM_H)
    set(_probe_dir "${CMAKE_BINARY_DIR}/PlatformH")
    set(_probe_script "${CMAKE_SOURCE_DIR}/Source/WTF/Scripts/generate-platform-args")
    file(MAKE_DIRECTORY "${_probe_dir}")
    _WEBKIT_WRITE_CONFIGURATION_HEADER("${_probe_dir}/cmakeconfig.h")
    _webkit_platform_args_empty_input(_probe_input)
    _webkit_platform_args_clang_prefix(_probe_command
        "${_probe_dir}/probe.d" probe "${CMAKE_SOURCE_DIR}/Source/WTF" "${_probe_dir}")
    _webkit_platform_feature_defines_flags(_probe_flags "${CMAKE_SOURCE_DIR}")
    list(APPEND _probe_command ${_probe_flags} "${_probe_input}")
    list(JOIN _probe_command "\n" _probe_command_lines)
    file(WRITE "${_probe_dir}/command.txt" "${_probe_command_lines}\n")

    execute_process(
        COMMAND ${Python_EXECUTABLE} "${_probe_script}" --cmake-probe
            --output "${_probe_dir}/values.cmake" --cmakeconfig "${_probe_dir}/cmakeconfig.h"
            -- ${_probe_command}
        WORKING_DIRECTORY "${_probe_dir}"
        TIMEOUT 120
        COMMAND_ERROR_IS_FATAL ANY)
    include("${_probe_dir}/values.cmake")

    set(_probe_on_count 0)
    set(_probe_changed "")
    set(_probe_rejected "")
    foreach (_name IN LISTS _WEBKIT_PLATFORM_H_OWNED_OPTIONS)
        if (WEBKIT_PLATFORM_H_${_name})
            set(_probe_value ON)
            math(EXPR _probe_on_count "${_probe_on_count} + 1")
        else ()
            set(_probe_value OFF)
        endif ()
        set(${_name} ${_probe_value})
        if (DEFINED _WEBKIT_PLATFORM_H_DROPPED_CACHE_${_name})
            if (_WEBKIT_PLATFORM_H_DROPPED_CACHE_${_name})
                set(_probe_cached ON)
            else ()
                set(_probe_cached OFF)
            endif ()
            if (NOT _probe_cached STREQUAL _probe_value)
                if (_WEBKIT_PLATFORM_H_DROPPED_CACHE_IS_STALE_${_name})
                    list(APPEND _probe_changed "${_name} is now ${_probe_value}")
                else ()
                    list(APPEND _probe_rejected "-D${_name}=${_probe_cached}: wtf/Platform.h sets it to ${_probe_value} for this build")
                endif ()
            endif ()
            unset(_WEBKIT_PLATFORM_H_DROPPED_CACHE_${_name})
            unset(_WEBKIT_PLATFORM_H_DROPPED_CACHE_IS_STALE_${_name})
        endif ()
    endforeach ()
    if (_probe_rejected)
        list(JOIN _probe_rejected "\n  " _probe_rejected)
        message(FATAL_ERROR "On this port wtf/Platform.h decides these features, so CMake can't change them:\n"
            "  ${_probe_rejected}\n"
            "Remove them from the cmake command line or preset (for build-webkit, drop the matching --<feature> "
            "or --no-<feature> switch) and run cmake again. To build with a different value, change the "
            "feature's rule in wtf/Platform.h, as an Xcode build would need.")
    endif ()

    # WebKitFeatures.cmake lists dependencies between some of these features and CMake
    # options. Platform.h checks only a few of them, and CMake can't turn an owned feature off.
    set(_probe_unmet "")
    foreach (_name IN LISTS _WEBKIT_PLATFORM_H_OWNED_OPTIONS _WEBKIT_AVAILABLE_OPTIONS)
        foreach (_probe_dependency IN LISTS _WEBKIT_AVAILABLE_OPTIONS_${_name}_DEPENDENCIES)
            if (_name IN_LIST _WEBKIT_PLATFORM_H_OWNED_OPTIONS)
                if (WEBKIT_PLATFORM_H_${_name} AND NOT _probe_dependency IN_LIST _WEBKIT_PLATFORM_H_OWNED_OPTIONS AND NOT ${_probe_dependency})
                    list(APPEND _probe_unmet "${_name} needs ${_probe_dependency}, which is OFF, but wtf/Platform.h turns ${_name} on. Turn ${_probe_dependency} back on, or change the rule for ${_name} in wtf/Platform.h.")
                endif ()
            elseif (${_name} AND _probe_dependency IN_LIST _WEBKIT_PLATFORM_H_OWNED_OPTIONS AND NOT WEBKIT_PLATFORM_H_${_probe_dependency})
                list(APPEND _probe_unmet "${_name} needs ${_probe_dependency}, which wtf/Platform.h turns off for this build. Turn ${_name} off.")
            endif ()
        endforeach ()
    endforeach ()
    if (_probe_unmet)
        list(JOIN _probe_unmet "\n  " _probe_unmet)
        message(FATAL_ERROR "Feature dependencies aren't met:\n  ${_probe_unmet}")
    endif ()

    foreach (_name IN LISTS _WEBKIT_PLATFORM_H_OWNED_OPTIONS)
        variable_watch(${_name} _WEBKIT_PLATFORM_H_OWNED_OPTION_ACCESS)
    endforeach ()
    list(LENGTH _WEBKIT_PLATFORM_H_OWNED_OPTIONS _probe_count)
    message(STATUS "wtf/Platform.h owns ${_probe_count} features, ${_probe_on_count} on")
    if (_probe_changed)
        list(JOIN _probe_changed ", " _probe_changed)
        message(WARNING "Ignored the values cached for options before wtf/Platform.h owned them: ${_probe_changed}")
    endif ()
    if (WEBKIT_PLATFORM_H_OVERRIDES)
        list(JOIN WEBKIT_PLATFORM_H_OVERRIDES ", " _probe_overrides)
        message(STATUS "cmakeconfig.h overrides wtf/Platform.h (CMake:Platform.h): ${_probe_overrides}")
    endif ()

    # Reconfigure when a header the answers came from changes. Depfiles escape $ as $$.
    file(READ "${_probe_dir}/probe.d" _probe_depfile)
    string(REGEX REPLACE "^[^:]*:" "" _probe_depfile "${_probe_depfile}")
    string(REGEX REPLACE "\\\\\r?\n" " " _probe_depfile "${_probe_depfile}")
    string(REPLACE "$$" "$" _probe_depfile "${_probe_depfile}")
    separate_arguments(_probe_depfile UNIX_COMMAND "${_probe_depfile}")
    foreach (_probe_header IN LISTS _probe_depfile)
        cmake_path(IS_PREFIX CMAKE_SOURCE_DIR "${_probe_header}" NORMALIZE _probe_in_source)
        if (_probe_in_source)
            set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_probe_header}")
        endif ()
    endforeach ()
    set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_probe_script}")

    set(WEBKIT_PLATFORM_H_READS_FILE "${_probe_dir}/cmake-reads.txt")
    cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _WEBKIT_WRITE_PLATFORM_H_READS)

    foreach (_probe_var IN ITEMS _name _probe_cached _probe_changed _probe_command _probe_command_lines
            _probe_count _probe_dependency _probe_depfile _probe_dir _probe_flags _probe_header _probe_in_source
            _probe_input _probe_on_count _probe_overrides _probe_rejected _probe_script _probe_unmet _probe_value)
        unset(${_probe_var})
    endforeach ()
    unset(_probe_var)
endmacro()

function(_WEBKIT_PLATFORM_H_OWNED_OPTION_ACCESS _variable _access)
    if (_access STREQUAL "READ_ACCESS")
        set_property(GLOBAL APPEND PROPERTY _WEBKIT_PLATFORM_H_READS ${_variable})
    else ()
        message(FATAL_ERROR "${_variable} comes from wtf/Platform.h on this port, so CMake code can't set or unset it (${_access}).")
    endif ()
endfunction()

# The values that CMake read, for the build to check against what it compiles with.
function(_WEBKIT_WRITE_PLATFORM_H_READS)
    get_property(_reads GLOBAL PROPERTY _WEBKIT_PLATFORM_H_READS)
    list(REMOVE_DUPLICATES _reads)
    list(SORT _reads)
    set(_contents "")
    foreach (_name IN LISTS _reads)
        if (WEBKIT_PLATFORM_H_${_name})
            string(APPEND _contents "${_name}=1\n")
        else ()
            string(APPEND _contents "${_name}=0\n")
        endif ()
    endforeach ()
    # Rewrite only on change: the build-time check depends on this file.
    if (EXISTS "${WEBKIT_PLATFORM_H_READS_FILE}")
        file(READ "${WEBKIT_PLATFORM_H_READS_FILE}" _previous)
        if (_previous STREQUAL _contents)
            return ()
        endif ()
    endif ()
    file(WRITE "${WEBKIT_PLATFORM_H_READS_FILE}" "${_contents}")
endfunction()

macro(WEBKIT_OPTION_CONFLICT _name _conflict)
    _ENSURE_OPTION_MODIFICATION_IS_ALLOWED()
    _ENSURE_IS_WEBKIT_OPTION(${_name})
    _ENSURE_IS_WEBKIT_OPTION(${_conflict})

    list(APPEND _WEBKIT_AVAILABLE_OPTIONS_${_name}_CONFLICTS ${_conflict})
endmacro()

macro(WEBKIT_OPTION_DEPEND _name _depend)
    _ENSURE_OPTION_MODIFICATION_IS_ALLOWED()
    _ENSURE_IS_WEBKIT_OPTION(${_name})
    _ENSURE_IS_WEBKIT_OPTION(${_depend})

    list(APPEND _WEBKIT_AVAILABLE_OPTIONS_${_name}_DEPENDENCIES ${_depend})
endmacro()

# We can't use WEBKIT_OPTION_DEFINE for USE_64KB_PAGE_BLOCK because it's needed to set the default
# value of other options. Why do we need this option? Because JSC and bmalloc both want to know the
# userspace page size at compile time, which is impossible on Linux because it's a runtime setting.
# We cannot test the system page size at build time in hopes that it will be the same on the target
# system, because (a) cross compiling wouldn't work, and (b) the build system could use a different
# page size than the target system (which will be true for Fedora aarch64, because Fedora is built
# using RHEL), so the best we can do is guess based on based on the target CPU architecture. In
# practice, guessing works for all architectures except aarch64 (unless unusual page sizes are
# used), but it fails for aarch64 because distros are split between using 4 KB and 64 KB pages
# there. Most distros (including Fedora) use 4 KB, but enterprise distros support both 4 KB and
# 64 KB. Since there is no way to guess correctly, the best we can do is provide an option for it.
# You should probably only use this if building for aarch64.
option(USE_64KB_PAGE_BLOCK "Support 64 KB userspace page size (reduces security and performance)" OFF)

macro(WEBKIT_OPTION_BEGIN)
    set(_SETTING_WEBKIT_OPTIONS TRUE)

    if (USE_64KB_PAGE_BLOCK)
        set(ENABLE_JIT_DEFAULT OFF)
        set(ENABLE_FTL_DEFAULT OFF)
        set(USE_SYSTEM_MALLOC_DEFAULT OFF)
        set(USE_MIMALLOC_DEFAULT ON)
        if (WTF_CPU_ARM64)
            set(ENABLE_C_LOOP_DEFAULT OFF)
            set(ENABLE_SAMPLING_PROFILER_DEFAULT ON)
        else ()
            message(WARNING "Building with USE_64KB_PAGE_BLOCK on an architecture other than aarch64 is unusual. Are you sure you want USE_64KB_PAGE_BLOCK?")
            set(ENABLE_C_LOOP_DEFAULT ON)
            set(ENABLE_SAMPLING_PROFILER_DEFAULT OFF)
        endif ()
    elseif (WTF_CPU_ARM64 OR WTF_CPU_X86_64)
        set(ENABLE_JIT_DEFAULT ON)
        set(ENABLE_FTL_DEFAULT ON)
        set(USE_SYSTEM_MALLOC_DEFAULT OFF)
        set(USE_MIMALLOC_DEFAULT OFF)
        set(ENABLE_C_LOOP_DEFAULT OFF)
        set(ENABLE_SAMPLING_PROFILER_DEFAULT ON)
    elseif (WTF_CPU_RISCV64)
        set(ENABLE_JIT_DEFAULT ON)
        set(ENABLE_FTL_DEFAULT ON)
        set(USE_SYSTEM_MALLOC_DEFAULT OFF)
        set(USE_MIMALLOC_DEFAULT ON)
        set(ENABLE_C_LOOP_DEFAULT OFF)
        set(ENABLE_SAMPLING_PROFILER_DEFAULT OFF)
    else ()
        set(ENABLE_JIT_DEFAULT OFF)
        set(ENABLE_FTL_DEFAULT OFF)
        set(USE_SYSTEM_MALLOC_DEFAULT ON)
        set(USE_MIMALLOC_DEFAULT OFF)
        set(ENABLE_C_LOOP_DEFAULT ON)
        set(ENABLE_SAMPLING_PROFILER_DEFAULT OFF)
    endif ()

    if (ENABLE_C_LOOP_DEFAULT)
        set(ENABLE_WEBASSEMBLY_DEFAULT OFF)
    else ()
        set(ENABLE_WEBASSEMBLY_DEFAULT ON)
    endif ()

    if (APPLE)
        set(USE_ISO_MALLOC_DEFAULT OFF)
    else ()
        set(USE_ISO_MALLOC_DEFAULT ON)
    endif ()

    if (DEFINED ClangTidy_EXE OR DEFINED IWYU_EXE)
        message(STATUS "Unified builds are disabled when analyzing sources")
        set(ENABLE_UNIFIED_BUILDS_DEFAULT OFF)
    else ()
        set(ENABLE_UNIFIED_BUILDS_DEFAULT ON)
    endif ()

    # Default the Swift prototype features on for GTK/WPE, but only when the toolchain
    # can build it: Clang (not GCC) with a new-enough Swift. Otherwise they stay off;
    # an explicit -D against such a toolchain is rejected in WEBKIT_OPTION_END.
    #
    # If the value was already set before this point (e.g. by a platform config),
    # keep whatever is already defined.
    # When cross-building default to off, because the auto-detection here would pick
    # up the host swiftc instead of a cross-aware one and break the target build.
    # Unless the toolchain sets CMAKE_Swift_COMPILER_TARGET for its own swiftc.
    if (CMAKE_CROSSCOMPILING AND NOT CMAKE_Swift_COMPILER_TARGET)
        set(_swift_cross_toolchain_unknown TRUE)
    else ()
        set(_swift_cross_toolchain_unknown FALSE)
    endif ()
    if (NOT DEFINED ENABLE_BACK_FORWARD_LIST_SWIFT_DEFAULT)
        if (_swift_cross_toolchain_unknown)
            set(_swift_features_default OFF)
        elseif (COMPILER_IS_CLANG)
            _WEBKIT_DETECT_SWIFT_CXX_INTEROP_SUPPORT(_swift_interop_ok)
            if (_swift_interop_ok)
                set(_swift_features_default ON)
            else ()
                set(_swift_features_default OFF)
            endif ()
        else ()
            set(_swift_features_default OFF)
        endif ()

        set(ENABLE_BACK_FORWARD_LIST_SWIFT_DEFAULT ${_swift_features_default})
    endif ()

    if (NOT DEFINED ENABLE_JAVASCRIPTCORE_TOOLS)
        # Currently, libJavaScriptCoreTools relies on Mach API (for the corpse code). Hence,
        # only Apple platforms are supported. Simulators and MacCatalyst are not supported by design.
        if (APPLE AND NOT WEBKIT_SDK_IS_SIMULATOR AND NOT WEBKIT_SDK_IS_MACCATALYST)
            set(ENABLE_JAVASCRIPTCORE_TOOLS ON)
        else ()
            set(ENABLE_JAVASCRIPTCORE_TOOLS OFF)
        endif ()
    endif ()
    if (NOT APPLE)
        SET_AND_EXPOSE_TO_BUILD(ENABLE_LIB_JSC_TOOLS ${ENABLE_JAVASCRIPTCORE_TOOLS})
    endif ()

    # Annotating WTF's ref-counted base classes for Swift needs Swift 6.4 or newer;
    # older toolchains don't apply the annotation to derived classes. Cocoa ports
    # gate this in PlatformEnable.h on the SDK version instead.
    if (NOT DEFINED ENABLE_SWIFT_BASE_CLASS_ANNOTATIONS_DEFAULT)
        set(ENABLE_SWIFT_BASE_CLASS_ANNOTATIONS_DEFAULT OFF)
        if (NOT APPLE AND NOT _swift_cross_toolchain_unknown)
            _WEBKIT_DETECT_SWIFT_VERSION_NUMBER(_swift_version_number)
            if (_swift_version_number AND _swift_version_number VERSION_GREATER_EQUAL 6.4)
                set(ENABLE_SWIFT_BASE_CLASS_ANNOTATIONS_DEFAULT ON)
            endif ()
        endif ()
    endif ()

    WEBKIT_OPTION_DEFINE(ENABLE_ACCESSIBILITY_ISOLATED_TREE "Toggle accessibility isolated tree support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_API_TESTS "Enable public API unit tests" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY "Toggle Apple Pay support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_AUTOMATIC_RELOAD_LINE_ITEM "Toggle Apple Pay automatic reload line item support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_AUTOMATIC_RELOAD_PAYMENTS "Toggle Apple Pay automatic reload payments support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_COUPON_CODE "Toggle Apple Pay coupon code support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_DEFERRED_LINE_ITEM "Toggle Apple Pay deferred line item support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_DEFERRED_PAYMENTS "Toggle Apple Pay deferred payments support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_DELEGATED_REQUEST "Toggle Apple Pay delegated request support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_DISBURSEMENTS "Toggle Apple Pay disbursements support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_INSTALLMENTS "Toggle Apple Pay installments support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_LATER "Toggle Apple Pay Later support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_LATER_AVAILABILITY "Toggle Apple Pay Later availability support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_MERCHANT_CATEGORY_CODE "Toggle Apple Pay merchant category code support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_MULTI_MERCHANT_PAYMENTS "Toggle Apple Pay multi-merchant payments support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_PAYMENT_ORDER_DETAILS "Toggle Apple Pay payment order details support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_RECURRING_LINE_ITEM "Toggle Apple Pay recurring line item support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_RECURRING_PAYMENTS "Toggle Apple Pay recurring payments support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_REFERENCE_SESSION "Toggle Apple Pay reference session support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_SELECTED_SHIPPING_METHOD "Toggle Apple Pay selected shipping method support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_SHIPPING_CONTACT_EDITING_MODE "Toggle Apple Pay shipping contact editing mode support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLE_PAY_SHIPPING_METHOD_DATE_COMPONENTS_RANGE "Toggle Apple Pay shipping method date range support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_APPLICATION_MANIFEST "Toggle Application Manifest support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_ASYNC_SCROLLING "Enable asynchronous scrolling" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_ATTACHMENT_ELEMENT "Toggle Attachment Element support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_AUTOCAPITALIZE "Toggle autocapitalize support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_AV1 "Toggle AV1 codec support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_AVF_CAPTIONS "Toggle AVFoundation caption support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_BACK_FORWARD_LIST_SWIFT "Toggle Swift back forward list" PRIVATE ${ENABLE_BACK_FORWARD_LIST_SWIFT_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_BREAKPAD "Toggle breakpad minidump support." PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_BUBBLEWRAP_SANDBOX "Toggle Bubblewrap sandboxing support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_CACHE_PARTITIONING "Toggle cache partitioning support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_CONNECTED_VOLUMETRIC_SCENE "Toggle connected volumetric scene support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_CONTENT_EXTENSIONS "Toggle Content Extensions support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_CONTENT_FILTERING "Toggle content filtering support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_CONTEXT_MENUS "Toggle Context Menu support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_CSS_TAP_HIGHLIGHT_COLOR "Toggle CSS -webkit-tap-highlight-color support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_CURSOR_VISIBILITY "Toggle cursor visibility support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_C_LOOP "Enable CLoop interpreter" PRIVATE ${ENABLE_C_LOOP_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_DARK_MODE_CSS "Toggle Dark Mode CSS support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_DATACUE_VALUE "Toggle datacue value support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_DEVICE_ORIENTATION "Toggle Device Orientation support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_DFG_JIT "Toggle data flow graph JIT tier" PRIVATE ${ENABLE_JIT_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_DRAG_SUPPORT "Toggle support of drag actions (including selection of text with mouse)" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_ENCRYPTED_MEDIA "Toggle EME V3 support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_EXPERIMENTAL_FEATURES "Enable experimental features" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_FTL_JIT "Toggle FTL JIT support" PRIVATE ${ENABLE_FTL_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_FULLSCREEN_API "Toggle Fullscreen API support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_GAMEPAD "Toggle Gamepad support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_GEOLOCATION "Toggle Geolocation support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_GPU_PROCESS "Toggle GPU Process support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_GPU_PROCESS_SPATIAL_PORTAL "Toggle Spatial CSS Portal support for GPU Process models" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_IMAGE_DIFF "Toggle image diff support for layout tests" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_INSPECTOR_ALTERNATE_DISPATCHERS "Toggle inspector alternate dispatchers support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_INSPECTOR_EXTENSIONS "Toggle inspector web extensions support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_INSPECTOR_TELEMETRY "Toggle inspector telemetry support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_IOS_GESTURE_EVENTS "Toggle iOS gesture events support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_IOS_TOUCH_EVENTS "Toggle iOS touch events support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_IPC_TESTING_SWIFT "Toggle Swift-based IPC testing support" PRIVATE ${ENABLE_BACK_FORWARD_LIST_SWIFT_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_JAVASCRIPT_SHELL "Toggle JavaScript shell and testing support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_JIT "Toggle JustInTime JavaScript support" PRIVATE ${ENABLE_JIT_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_LAYOUT_TESTS "Toggle layout test support (DumpRenderTree/WebkitTestRunner)" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_LEGACY_CUSTOM_PROTOCOL_MANAGER "Toggle legacy protocol manager support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_LEGACY_ENCRYPTED_MEDIA "Toggle Legacy EME V2 support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_LLVM_PROFILE_GENERATION "Include LLVM's instrumentation to generate profiles for PGO" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MALLOC_HEAP_BREAKDOWN "Whether to enable malloc heap breakdown." PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MAC_GESTURE_EVENTS "Toggle macOS gesture events support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MATHML "Toggle MathML support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_CAPTURE "Toggle Media Capture support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_CONTROLS_CONTEXT_MENUS "Toggle Media controls context menus." PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_RECORDER "Toggle Media Recorder support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_SESSION "Toggle Media Session support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_SESSION_COORDINATOR "Toggle Media Session Coordinator support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_SESSION_PLAYLIST "Toggle Media Session Playlist support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_SOURCE "Toggle Media Source support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_SOURCE_IN_WORKERS "Toggle Media Source in Workers support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_STATISTICS "Toggle Media Statistics support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEDIA_STREAM "Toggle Media Stream support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MEMORY_SAMPLER "Toggle Memory Sampler support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MHTML "Toggle MHTML support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MINIBROWSER "Toggle MiniBrowser compilation." PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MODEL_ELEMENT "Toggle Model Element support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_MOUSE_CURSOR_SCALE "Toggle Scaled mouse cursor support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_NAVIGATOR_STANDALONE "Toogle standalone navigator support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_NOTIFICATIONS "Toggle Notifications support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_OFFSCREEN_CANVAS "Toggle OffscreenCanvas support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_OFFSCREEN_CANVAS_IN_WORKERS "Toggle OffscreenCanvas in Workers support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_ORIENTATION_EVENTS "Toggle Orientation Events support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PAYMENT_REQUEST "Toggle Payment Request support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PDFJS "Toggle PDF documents support using PDF.js" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PDF_HUD "Toggle PDF HUD support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PDF_PLUGIN "Toggle PDF plugin support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PDFKIT_PLUGIN "Toggle PDFKit plugin support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_UNIFIED_PDF "Toggle unified PDF support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PERIODIC_MEMORY_MONITOR "Toggle periodical memory monitor support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_UIPROCESS_PERIODIC_MEMORY_MONITOR "Toggle UIProcess periodic memory monitor support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PHONE_NUMBER_POSSESSION "Toggle Phone Number Possession API support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PICTURE_IN_PICTURE_API "Toggle Picture-in-Picture API support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_POINTER_LOCK "Toggle pointer lock support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PREDEFINED_COLOR_SPACE_DISPLAY_P3 "Toggle display-p3 PredefinedColorSpace enum values" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_PREDEFINED_COLOR_SPACE_REC2100 "Toggle rec2100-* PredefinedColorSpace enum values" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_REFTRACKER "Enable debugging tools for tracking RAII objects" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_RELEASE_LOG "Toggle release log support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_REMOTE_INSPECTOR "Toggle remote inspector support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_RESOURCE_USAGE "Toggle resource usage support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_SAMPLING_PROFILER "Toggle sampling profiler support" PRIVATE ${ENABLE_SAMPLING_PROFILER_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_SANDBOX_EXTENSIONS "Toggle sandbox extensions support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_SERVICE_CONTROLS "Toggle service controls support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_SHAREABLE_RESOURCE "Toggle network shareable resources support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_SMOOTH_SCROLLING "Toggle smooth scrolling" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_SPATIAL_PORTAL "Toggle Spatial CSS Portal support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_SPEECH_SYNTHESIS "Toggle Speech Synthesis API support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_SPELLCHECK "Toggle Spellchecking support (requires Enchant)" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_STREAMING_IPC_IN_LOG_FORWARDING "Toggle streaming connection in WebKit::LogStream" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_SWIFT_BASE_CLASS_ANNOTATIONS "Toggle Swift reference counting annotations on WTF base classes" PRIVATE ${ENABLE_SWIFT_BASE_CLASS_ANNOTATIONS_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_TELEPHONE_NUMBER_DETECTION "Toggle telephone number detection support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_THUNDER "Toggle EME V3 Thunder support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_TOUCH_EVENTS "Toggle Touch Events support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_UNIFIED_BUILDS "Toggle unified builds" PRIVATE ${ENABLE_UNIFIED_BUILDS_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_USER_MESSAGE_HANDLERS "Toggle user script message handler support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_VARIATION_FONTS "Toggle variation fonts support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_VIDEO "Toggle Video support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_VIDEO_PRESENTATION_MODE "Toggle Video presentation mode support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_VIDEO_USES_ELEMENT_FULLSCREEN "Toggle video element fullscreen support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBASSEMBLY "Toggle WebAssembly support" PRIVATE ${ENABLE_WEBASSEMBLY_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_WEBASSEMBLY_BBQJIT "Toggle WebAssembly BBQ JIT support" PRIVATE ${ENABLE_FTL_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_WEBASSEMBLY_OMGJIT "Toggle WebAssembly OMG JIT support" PRIVATE ${ENABLE_FTL_DEFAULT})
    WEBKIT_OPTION_DEFINE(ENABLE_WEBDRIVER "Toggle WebDriver service process" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBDRIVER_BIDI "Toggler WebDriver BiDi protocol support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBDRIVER_KEYBOARD_GRAPHEME_CLUSTERS "Toggle WebDriver allowing grapheme clusters to be sent as a series of characters to a single action step" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBDRIVER_KEYBOARD_INTERACTIONS "Toggle WebDriver keyboard interactions" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBDRIVER_MOUSE_INTERACTIONS "Toggle WebDriver mouse interactions" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBDRIVER_TOUCH_INTERACTIONS "Toggle WebDriver touch interactions" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBDRIVER_WHEEL_INTERACTIONS "Toggle WebDriver wheel interactions" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBGL "Toggle WebGL support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBGL_WEBGPU "Toggle the WebGL implementation that runs ANGLE in the Web Process on its WebGPU backend" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBGPU "Toggle WebGPU support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBGPU_SWIFT "Toggle the WebGPU Swift implementation" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBKIT_OVERFLOW_SCROLLING_CSS_PROPERTY "Toggle accelerated scrolling support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBKIT_TOUCH_CALLOUT_CSS_PROPERTY "Toggle -webkit-touch-callout CSS property" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBXR "Toggle WebXR support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBXR_ANCHORS "Toggle WebXR Anchors Module support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBXR_HIT_TEST "Toggle WebXR Hit Test Module support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBXR_LAYERS "Toggle WebXR Layers support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEBXR_PLANE_DETECTION "Toggle WebXR Plane Detection Module support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEB_API_STATISTICS "Toggle Web API statistics support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEB_AUDIO "Toggle Web Audio support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(ENABLE_WEB_AUTHN "Toggle Web AuthN support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEB_CODECS "Toggle WebCodecs support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WEB_RTC "Toggle WebRTC support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WIRELESS_PLAYBACK_TARGET "Toggle wireless playback target support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WK_WEB_EXTENSIONS "Toggle WebExtensions support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_WRITING_TOOLS "Toggle Writing Tools support" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(ENABLE_XSLT "Toggle XSLT support" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(USE_AVIF "Toggle support for AVIF images." PRIVATE ON)
    WEBKIT_OPTION_DEFINE(USE_EXTENSIONKIT "Toggle launching the auxiliary processes as ExtensionKit extensions rather than XPC services" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(USE_LCMS "Toggle support for image color management using libcms2" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(USE_ISO_MALLOC "Toggle IsoMalloc support" PRIVATE ${USE_ISO_MALLOC_DEFAULT})
    WEBKIT_OPTION_DEFINE(USE_JPEGXL "Toggle support for JPEG XL images" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(USE_SKIA "Whether to use Skia instead of Cairo." PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(USE_SKIA_ENCODERS "Whether to use Skia image encoders" PRIVATE ON)
    WEBKIT_OPTION_DEFINE(USE_SYSTEM_MALLOC "Toggle system allocator instead of WebKit's custom allocator" PRIVATE ${USE_SYSTEM_MALLOC_DEFAULT})
    WEBKIT_OPTION_DEFINE(USE_MIMALLOC "Toggle mimalloc instead of WebKit's custom allocator" PRIVATE ${USE_MIMALLOC_DEFAULT})
    WEBKIT_OPTION_DEFINE(USE_PGO_PROFILE "Use PGO profile data for optimization (set PGO_PROFILE_PATH)" PRIVATE OFF)
    WEBKIT_OPTION_DEFINE(USE_WOFF2 "Toggle support for WOFF2 Web Fonts through libwoff2" PRIVATE ON)

    WEBKIT_OPTION_CONFLICT(ENABLE_JIT ENABLE_C_LOOP)
    WEBKIT_OPTION_CONFLICT(ENABLE_LLVM_PROFILE_GENERATION USE_PGO_PROFILE)
    WEBKIT_OPTION_CONFLICT(ENABLE_SAMPLING_PROFILER ENABLE_C_LOOP)
    WEBKIT_OPTION_CONFLICT(ENABLE_WEBASSEMBLY ENABLE_C_LOOP)

    WEBKIT_OPTION_DEPEND(ENABLE_WEB_RTC ENABLE_MEDIA_STREAM)
    WEBKIT_OPTION_DEPEND(ENABLE_CONNECTED_VOLUMETRIC_SCENE ENABLE_SPATIAL_PORTAL)
    WEBKIT_OPTION_DEPEND(ENABLE_PHONE_NUMBER_POSSESSION ENABLE_WEB_AUTHN)
    WEBKIT_OPTION_DEPEND(ENABLE_ENCRYPTED_MEDIA ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_LEGACY_ENCRYPTED_MEDIA ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_DFG_JIT ENABLE_JIT)
    WEBKIT_OPTION_DEPEND(ENABLE_FTL_JIT ENABLE_DFG_JIT)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBASSEMBLY_BBQJIT ENABLE_FTL_JIT)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBASSEMBLY_OMGJIT ENABLE_FTL_JIT)
    WEBKIT_OPTION_DEPEND(ENABLE_INSPECTOR_ALTERNATE_DISPATCHERS ENABLE_REMOTE_INSPECTOR)
    WEBKIT_OPTION_DEPEND(ENABLE_MEDIA_CONTROLS_CONTEXT_MENUS ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_MEDIA_RECORDER ENABLE_MEDIA_STREAM)
    WEBKIT_OPTION_DEPEND(ENABLE_MEDIA_SESSION ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_MEDIA_SOURCE ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_MEDIA_STREAM ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_THUNDER ENABLE_ENCRYPTED_MEDIA)
    WEBKIT_OPTION_DEPEND(ENABLE_VIDEO_PRESENTATION_MODE ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_VIDEO_USES_ELEMENT_FULLSCREEN ENABLE_VIDEO)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBGL_WEBGPU ENABLE_WEBGL)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBGL_WEBGPU ENABLE_WEBGPU)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBXR ENABLE_WEBGL)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBXR_ANCHORS ENABLE_WEBXR)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBXR_HIT_TEST ENABLE_WEBXR)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBXR_LAYERS ENABLE_WEBXR)
    WEBKIT_OPTION_DEPEND(ENABLE_WEBXR_PLANE_DETECTION ENABLE_WEBXR)
    WEBKIT_OPTION_DEPEND(USE_SKIA_ENCODERS USE_SKIA)
endmacro()

function(_WEBKIT_OPTION_ENFORCE_DEPENDS _name _resultvar)
    foreach (_dependency ${_WEBKIT_AVAILABLE_OPTIONS_${_name}_DEPENDENCIES})
        # WEBKIT_PROBE_PLATFORM_H() checks the features wtf/Platform.h owns, once it knows them.
        if (_dependency IN_LIST _WEBKIT_PLATFORM_H_OWNED_OPTIONS)
            continue ()
        endif ()
        if (NOT ${_dependency})
            message(STATUS "Disabling ${_name} since ${_dependency} is disabled.")
            set(${_name} OFF CACHE BOOL "" FORCE)
            set(${_resultvar} TRUE PARENT_SCOPE)
            break ()
        endif ()
    endforeach ()
endfunction()

function(_WEBKIT_OPTION_ENFORCE_ALL_DEPENDS)
    set(_OPTION_CHANGED TRUE)
    while (${_OPTION_CHANGED})
        set(_OPTION_CHANGED FALSE)
        foreach (_name ${_WEBKIT_AVAILABLE_OPTIONS})
            if (${_name})
                _WEBKIT_OPTION_ENFORCE_DEPENDS(${_name} _OPTION_CHANGED)
            endif ()
        endforeach ()
    endwhile ()
endfunction()

macro(_WEBKIT_OPTION_ENFORCE_CONFLICTS _name)
    foreach (_conflict ${_WEBKIT_AVAILABLE_OPTIONS_${_name}_CONFLICTS})
        if (${_conflict})
            message(FATAL_ERROR "${_name} conflicts with ${_conflict}. You must disable one or the other.")
        endif ()
    endforeach ()
endmacro()

macro(_WEBKIT_OPTION_ENFORCE_ALL_CONFLICTS)
    foreach (_name ${_WEBKIT_AVAILABLE_OPTIONS})
        if (${_name})
            _WEBKIT_OPTION_ENFORCE_CONFLICTS(${_name})
        endif ()
    endforeach ()
endmacro()

# enable_language(Swift) hasn't run yet and gets replaced by swiftc-wrapper
# anyway, so resolve swiftc from PATH like the wrapper does on non-Apple hosts.
# Honor SWIFTC first like enable_language(Swift). A cross toolchain sets it, and
# find_program() could pick a host swiftc from CMAKE_PREFIX_PATH.
macro(_WEBKIT_FIND_PROBE_SWIFTC _swiftc_var)
    set(${_swiftc_var} "${CMAKE_Swift_COMPILER}")
    if (NOT ${_swiftc_var} OR ${_swiftc_var} MATCHES "swiftc-wrapper")
        if (NOT _WEBKIT_PROBE_SWIFTC AND NOT "$ENV{SWIFTC}" STREQUAL "")
            get_filename_component(_probe_swiftc "$ENV{SWIFTC}" PROGRAM)
            if (EXISTS "${_probe_swiftc}")
                set(_WEBKIT_PROBE_SWIFTC "${_probe_swiftc}" CACHE FILEPATH "swiftc used to probe Swift support")
            endif ()
        endif ()
        find_program(_WEBKIT_PROBE_SWIFTC NAMES swiftc)
        set(${_swiftc_var} "${_WEBKIT_PROBE_SWIFTC}")
    endif ()
endmacro()

# Sets _result_var to the Swift toolchain's version number (e.g. "6.4"), or to an
# empty string if there is no usable swiftc.
function(_WEBKIT_DETECT_SWIFT_VERSION_NUMBER _result_var)
    if (DEFINED SWIFT_DETECTED_VERSION_NUMBER)
        set(${_result_var} "${SWIFT_DETECTED_VERSION_NUMBER}" PARENT_SCOPE)
        return ()
    endif ()

    _WEBKIT_FIND_PROBE_SWIFTC(_swiftc)
    set(_number "")
    if (_swiftc)
        execute_process(COMMAND "${_swiftc}" --version
            OUTPUT_VARIABLE _version ERROR_QUIET)
        if (_version MATCHES "Swift version ([0-9]+(\\.[0-9]+)*)")
            set(_number "${CMAKE_MATCH_1}")
        endif ()
    endif ()

    set(SWIFT_DETECTED_VERSION_NUMBER "${_number}" CACHE INTERNAL "Detected Swift toolchain version number")
    set(${_result_var} "${_number}" PARENT_SCOPE)
endfunction()

# Probe whether the Swift toolchain is new enough for WebKit's Swift/C++ reverse
# interop, which needs the -emit-clang-header-min-access frontend flag (first
# shipped in Swift 6.3; 6.2 and earlier reject it with "unknown argument"). Tests
# the flag directly instead of parsing version strings, and is biased toward
# "supported": only that exact diagnostic counts as too-old, so an unrelated
# probe failure or a future flag rename just lets the build proceed.
function(_WEBKIT_DETECT_SWIFT_CXX_INTEROP_SUPPORT _result_var)
    if (DEFINED SWIFT_CXX_INTEROP_SUPPORTED)
        set(${_result_var} ${SWIFT_CXX_INTEROP_SUPPORTED} PARENT_SCOPE)
        return ()
    endif ()

    _WEBKIT_FIND_PROBE_SWIFTC(_swiftc)

    set(_supported FALSE)
    set(_version "not found")
    if (_swiftc)
        execute_process(COMMAND "${_swiftc}" --version
            OUTPUT_VARIABLE _version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        string(REGEX REPLACE "\n.*" "" _version "${_version}")

        set(_probe_src "${CMAKE_BINARY_DIR}/CMakeFiles/swift-interop-probe.swift")
        set(_probe_hdr "${CMAKE_BINARY_DIR}/CMakeFiles/swift-interop-probe.h")
        file(WRITE "${_probe_src}" "public func __webkitSwiftInteropProbe() {}\n")
        execute_process(
            COMMAND "${_swiftc}" -typecheck
                -emit-clang-header-path "${_probe_hdr}"
                -Xfrontend -emit-clang-header-min-access -Xfrontend internal
                "${_probe_src}"
            RESULT_VARIABLE _probe_result OUTPUT_QUIET ERROR_VARIABLE _probe_stderr)
        if (NOT _probe_stderr MATCHES "unknown argument: '-emit-clang-header-min-access'")
            set(_supported TRUE)
        endif ()
        file(REMOVE "${_probe_src}" "${_probe_hdr}")
    endif ()

    set(SWIFT_CXX_INTEROP_SUPPORTED ${_supported} CACHE INTERNAL
        "Whether the Swift toolchain supports the C++-interop reverse-header flags WebKit needs")
    set(SWIFT_DETECTED_VERSION "${_version}" CACHE INTERNAL "Detected Swift toolchain version string")
    set(${_result_var} ${_supported} PARENT_SCOPE)
endfunction()

macro(WEBKIT_OPTION_END)
    set(_SETTING_WEBKIT_OPTIONS FALSE)

    list(SORT _WEBKIT_AVAILABLE_OPTIONS)
    set(_MAX_FEATURE_LENGTH 0)
    foreach (_name ${_WEBKIT_AVAILABLE_OPTIONS})
        string(LENGTH ${_name} _name_length)
        if (_name_length GREATER _MAX_FEATURE_LENGTH)
            set(_MAX_FEATURE_LENGTH ${_name_length})
        endif ()

        option(${_name} "${_WEBKIT_AVAILABLE_OPTIONS_DESCRIPTION_${_name}}" ${_WEBKIT_AVAILABLE_OPTIONS_INITIAL_VALUE_${_name}})
        if (NOT ${_WEBKIT_AVAILABLE_OPTIONS_IS_PUBLIC_${_name}})
            mark_as_advanced(FORCE ${_name})
        endif ()
    endforeach ()

    if (ENABLE_LAYOUT_TESTS AND NOT DEVELOPER_MODE)
        set(ENABLE_LAYOUT_TESTS OFF)
        message(STATUS "Disabling ENABLE_LAYOUT_TESTS since DEVELOPER_MODE is disabled.")
    endif ()

    # Run through every possible depends to make sure we have disabled anything
    # that could cause an unnecessary conflict before processing conflicts.
    _WEBKIT_OPTION_ENFORCE_ALL_DEPENDS()
    _WEBKIT_OPTION_ENFORCE_ALL_CONFLICTS()

    foreach (_name ${_WEBKIT_AVAILABLE_OPTIONS})
        if (${_name})
            list(APPEND FEATURE_DEFINES ${_name})
            set(FEATURE_DEFINES_WITH_SPACE_SEPARATOR "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR} ${_name}")
        endif ()
    endforeach ()

    # Swift/C++ interop is Clang-only: GCC builds link but crash at runtime (the
    # Swift-emitted C++ thunks rely on Clang ABI details), so refuse to configure
    # a Swift feature under a non-Clang compiler.
    if (NOT COMPILER_IS_CLANG)
        if (ENABLE_BACK_FORWARD_LIST_SWIFT OR ENABLE_IPC_TESTING_SWIFT)
            message(FATAL_ERROR
                "Swift/C++ interop on the GLib ports requires Clang, but the "
                "configured C++ compiler is ${CMAKE_CXX_COMPILER_ID}. Re-run "
                "the configure step with CC=clang CXX=clang++, or pass "
                "-DENABLE_BACK_FORWARD_LIST_SWIFT=OFF -DENABLE_IPC_TESTING_SWIFT=OFF.")
        endif ()
    endif ()

    # A Swift feature still on with a too-old toolchain was requested explicitly
    # (the default declines to auto-enable it), so fail loudly rather than drop it
    # silently. Apple is gated elsewhere; non-Clang is already rejected above.
    if (NOT APPLE AND COMPILER_IS_CLANG AND (ENABLE_BACK_FORWARD_LIST_SWIFT OR ENABLE_IPC_TESTING_SWIFT))
        _WEBKIT_DETECT_SWIFT_CXX_INTEROP_SUPPORT(_swift_interop_ok)
        if (NOT _swift_interop_ok)
            message(FATAL_ERROR
                "ENABLE_BACK_FORWARD_LIST_SWIFT or ENABLE_IPC_TESTING_SWIFT "
                "was requested, but the Swift toolchain is too old for WebKit's "
                "Swift/C++ interop: it lacks the -emit-clang-header-min-access "
                "frontend flag, first shipped in Swift 6.3 (6.2 and earlier do "
                "not have it). Detected: ${SWIFT_DETECTED_VERSION}. Install Swift "
                "6.3 or newer from swift.org and reconfigure, or pass "
                "-DENABLE_BACK_FORWARD_LIST_SWIFT=OFF -DENABLE_IPC_TESTING_SWIFT=OFF.")
        endif ()
    endif ()

    if (ENABLE_BACK_FORWARD_LIST_SWIFT OR ENABLE_IPC_TESTING_SWIFT)
        set(SWIFT_REQUIRED ON)
    else ()
        set(SWIFT_REQUIRED OFF)
    endif ()
endmacro()

macro(PRINT_WEBKIT_OPTIONS)
    message(STATUS "Enabled features:")

    set(_should_print_dots ON)
    foreach (_name ${_WEBKIT_AVAILABLE_OPTIONS})
        if (${_WEBKIT_AVAILABLE_OPTIONS_IS_PUBLIC_${_name}})
            string(LENGTH ${_name} _name_length)
            set(_message " ${_name} ")

            # Print dots on every other row, for readability.
            foreach (IGNORE RANGE ${_name_length} ${_MAX_FEATURE_LENGTH})
                if (${_should_print_dots})
                    set(_message "${_message}.")
                else ()
                    set(_message "${_message} ")
                endif ()
            endforeach ()

            set(_should_print_dots (NOT ${_should_print_dots}))

            set(_message "${_message} ${${_name}}")
            message(STATUS "${_message}")
        endif ()
    endforeach ()
endmacro()

set(_WEBKIT_CONFIG_FILE_VARIABLES "")
set(_WEBKIT_CONFIG_FILE_STRING_VARIABLES "")

macro(EXPOSE_VARIABLE_TO_BUILD _variable_name)
    list(APPEND _WEBKIT_CONFIG_FILE_VARIABLES ${_variable_name})
endmacro()

macro(EXPOSE_STRING_VARIABLE_TO_BUILD _variable_name)
    list(APPEND _WEBKIT_CONFIG_FILE_STRING_VARIABLES ${_variable_name})
endmacro()

macro(SET_AND_EXPOSE_TO_BUILD _variable_name)
    # It's important to handle the case where the value isn't passed, because often
    # during configuration an empty variable is the result of a failed package search.
    if (${ARGC} GREATER 1)
        set(_variable_value ${ARGV1})
    else ()
        set(_variable_value OFF)
    endif ()

    set(${_variable_name} ${_variable_value})
    EXPOSE_VARIABLE_TO_BUILD(${_variable_name})
endmacro()

macro(_ADD_CONFIGURATION_LINE_TO_HEADER_STRING _string _variable_name _output_variable_name)
    if (${${_variable_name}})
        set(${_string} "${_file_contents}#define ${_output_variable_name} 1\n")
    else ()
        set(${_string} "${_file_contents}#define ${_output_variable_name} 0\n")
    endif ()
endmacro()

macro(CREATE_CONFIGURATION_HEADER)
    _WEBKIT_WRITE_CONFIGURATION_HEADER("${CMAKE_BINARY_DIR}/cmakeconfig.h")
endmacro()

macro(_WEBKIT_WRITE_CONFIGURATION_HEADER _path)
    list(SORT _WEBKIT_CONFIG_FILE_VARIABLES)
    set(_file_contents "#ifndef CMAKECONFIG_H\n")
    set(_file_contents "${_file_contents}#define CMAKECONFIG_H\n\n")

    foreach (_variable_name ${_WEBKIT_CONFIG_FILE_VARIABLES})
        _ADD_CONFIGURATION_LINE_TO_HEADER_STRING(_file_contents ${_variable_name} ${_variable_name})
    endforeach ()
    foreach (_variable_name ${_WEBKIT_CONFIG_FILE_STRING_VARIABLES})
        set(_file_contents "${_file_contents}#define ${_variable_name} \"${${_variable_name}}\"\n")
    endforeach ()
    set(_file_contents "${_file_contents}\n#endif /* CMAKECONFIG_H */\n")

    file(WRITE "${_path}.tmp" "${_file_contents}")
    execute_process(COMMAND ${CMAKE_COMMAND}
        -E copy_if_different
        "${_path}.tmp"
        "${_path}"
    )
    file(REMOVE "${_path}.tmp")
endmacro()

macro(GET_WEBKIT_CONFIG_VARIABLES _set_vars)
    set(${_set_vars} "")
    foreach (_variable_name ${_WEBKIT_CONFIG_FILE_VARIABLES})
        if (${${_variable_name}})
            list(APPEND ${_set_vars} ${_variable_name})
        endif ()
    endforeach ()
endmacro()

macro(WEBKIT_CHECK_HAVE_INCLUDE _variable _header)
    check_include_file(${_header} ${_variable}_value)
    SET_AND_EXPOSE_TO_BUILD(${_variable} ${${_variable}_value})
endmacro()

macro(WEBKIT_CHECK_HAVE_FUNCTION _variable _function _header)
    check_symbol_exists(${_function} ${_header} ${_variable}_value)
    SET_AND_EXPOSE_TO_BUILD(${_variable} ${${_variable}_value})
endmacro()

macro(WEBKIT_CHECK_HAVE_SYMBOL _variable _symbol _header)
    check_symbol_exists(${_symbol} "${_header}" ${_variable}_value)
    SET_AND_EXPOSE_TO_BUILD(${_variable} ${${_variable}_value})
endmacro()

macro(WEBKIT_CHECK_HAVE_STRUCT _variable _struct _member _header)
    check_struct_has_member(${_struct} ${_member} "${_header}" ${_variable}_value)
    SET_AND_EXPOSE_TO_BUILD(${_variable} ${${_variable}_value})
endmacro()

option(ENABLE_EXPERIMENTAL_FEATURES "Enable experimental features" OFF)
SET_AND_EXPOSE_TO_BUILD(ENABLE_EXPERIMENTAL_FEATURES ${ENABLE_EXPERIMENTAL_FEATURES})

SET_AND_EXPOSE_TO_BUILD(USE_64KB_PAGE_BLOCK ${USE_64KB_PAGE_BLOCK})
