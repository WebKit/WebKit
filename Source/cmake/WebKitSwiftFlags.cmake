# Swift compiler flags shared by every target that compiles Swift.
#
# Rules of thumb when adding a flag:
#
#   * If Xcode sets it in CommonBase.xcconfig, it belongs here, applied
#     globally, with a comment naming the setting it mirrors.
#   * If Xcode sets it in a per-project xcconfig, it belongs in that project's
#     CMakeLists.txt / Platform*.cmake, applied with
#     webkit_target_add_swift_options.
#   * Anything that changes the clang importer's -Xcc set must reach *every*
#     Swift target identically, or the module-cache hash forks and the SDK PCMs
#     get rebuilt per-target. See _WEBKIT_COMPUTE_SWIFT_SHARED_CLANG_FLAGS in
#     WebKitMacros.cmake, which is the single home for shared -Xcc -D flags.
#
# Included from WebKitCommon.cmake after Options${PORT}.cmake, which is the
# earliest point where SWIFT_REQUIRED is known for every port.

if (NOT SWIFT_REQUIRED)
    return ()
endif ()

# Helpers

# Wraps a flat list of swiftc tokens into generator expressions that only apply
# to Swift sources.
#
#   -strict-memory-safety                 -> $<$<COMPILE_LANGUAGE:Swift>:-strict-memory-safety>
#   "-Werror ExistentialAny"              -> $<$<COMPILE_LANGUAGE:Swift>:SHELL:-Werror ExistentialAny>
#   "-Xcc -I/foo"                         -> $<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xcc -I/foo>
#
function(_webkit_swift_flag_genexes _outvar)
    set(_wrapped "")
    foreach (_opt IN LISTS ARGN)
        if (_opt MATCHES "^\\$<")
            list(APPEND _wrapped "${_opt}")
        elseif (_opt MATCHES " ")
            list(APPEND _wrapped "$<$<COMPILE_LANGUAGE:Swift>:SHELL:${_opt}>")
        else ()
            list(APPEND _wrapped "$<$<COMPILE_LANGUAGE:Swift>:${_opt}>")
        endif ()
    endforeach ()
    set(${_outvar} ${_wrapped} PARENT_SCOPE)
endfunction()

# Directory-scope counterpart of target_compile_options for Swift flags.
function(webkit_add_swift_options)
    _webkit_swift_flag_genexes(_opts ${ARGN})
    if (_opts)
        add_compile_options(${_opts})
    endif ()
endfunction()

# Target-scope counterpart. Use this instead of hand-writing
# $<$<COMPILE_LANGUAGE:Swift>:SHELL:...> strings.
function(webkit_target_add_swift_options _target)
    _webkit_swift_flag_genexes(_opts ${ARGN})
    if (_opts)
        target_compile_options(${_target} PRIVATE ${_opts})
    endif ()
endfunction()

function(_webkit_swift_targets_in_directory _dir _outvar)
    get_property(_targets DIRECTORY "${_dir}" PROPERTY BUILDSYSTEM_TARGETS)
    set(_swift_targets "")
    foreach (_target IN LISTS _targets)
        get_target_property(_sources ${_target} SOURCES)
        list(FILTER _sources INCLUDE REGEX "\\.swift$")
        if (_sources)
            list(APPEND _swift_targets ${_target})
        endif ()
    endforeach ()
    get_property(_subdirs DIRECTORY "${_dir}" PROPERTY SUBDIRECTORIES)
    foreach (_subdir IN LISTS _subdirs)
        _webkit_swift_targets_in_directory("${_subdir}" _subdir_targets)
        list(APPEND _swift_targets ${_subdir_targets})
    endforeach ()
    set(${_outvar} ${_swift_targets} PARENT_SCOPE)
endfunction()

# FIXME: Remove once swiftc's dependency scan hash includes the optimization level (rdar://192478621).
# Until then, a saved -incremental-dependency-scan from before a compile option change breaks the build.
function(_webkit_add_discard_swift_dependency_scans_target)
    _webkit_swift_targets_in_directory("${CMAKE_SOURCE_DIR}" _targets)
    string(TOUPPER "${CMAKE_BUILD_TYPE}" _config)
    set(_options "${CMAKE_Swift_FLAGS}\n${CMAKE_Swift_FLAGS_${_config}}\n")
    set(_scans "")
    foreach (_target IN LISTS _targets)
        get_target_property(_target_options ${_target} COMPILE_OPTIONS)
        string(APPEND _options "${_target}: ${_target_options}\n")
        get_target_property(_binary_dir ${_target} BINARY_DIR)
        list(APPEND _scans "${_binary_dir}/CMakeFiles/${_target}.dir/$<CONFIG>/${_target}.swiftmoduledeps")
    endforeach ()
    string(SHA256 _key "${_options}")

    set(_key_file "${CMAKE_BINARY_DIR}/SwiftCompileOptions.sha256")
    set(_stamp "${CMAKE_BINARY_DIR}/DiscardSwiftDependencyScans.stamp")
    file(GENERATE OUTPUT "${_key_file}" CONTENT "${_key}\n")
    add_custom_command(
        OUTPUT "${_stamp}"
        COMMAND "${CMAKE_COMMAND}" -E rm -f ${_scans}
        COMMAND "${CMAKE_COMMAND}" -E touch "${_stamp}"
        DEPENDS "${_key_file}"
        COMMENT "Discarding saved Swift dependency scans"
        VERBATIM
    )
    add_custom_target(DiscardSwiftDependencyScans DEPENDS "${_stamp}")
    foreach (_target IN LISTS _targets)
        add_dependencies(${_target} DiscardSwiftDependencyScans)
    endforeach ()
endfunction()

# Global flag sets

set(WEBKIT_SWIFT_LANGUAGE_FLAGS
    "-swift-version 6"
)

set(WEBKIT_SWIFT_UPCOMING_FEATURE_FLAGS
    "-enable-upcoming-feature ExistentialAny"
    "-enable-upcoming-feature InternalImportsByDefault"
    "-enable-upcoming-feature MemberImportVisibility"
    "-enable-upcoming-feature NonisolatedNonsendingByDefault"
)

set(WEBKIT_SWIFT_EXPERIMENTAL_FEATURE_FLAGS
    "-enable-experimental-feature DebugDescriptionMacro"
    "-enable-experimental-feature ForeignReferenceTypeInheritance"
    "-enable-experimental-feature ImportCxxMembersLazily"
    "-enable-experimental-feature SafeInteropWrappers"
    "-enable-experimental-feature SuppressedAssociatedTypesWithDefaults"
)

set(WEBKIT_SWIFT_MEMORY_SAFETY_FLAGS
    "-enable-experimental-feature ImportNonPublicCxxMembers"
    "-enable-experimental-feature LifetimeDependence"
    "-enable-experimental-feature Lifetimes"
    -strict-memory-safety
)

set(WEBKIT_SWIFT_MEMORY_SAFETY_ERROR_FLAGS
    "-Werror ForeignReferenceType"
    "-Werror RegionIsolation"
    "-Werror SendableClosureCaptures"
    "-Werror StrictMemorySafety"
)

set(WEBKIT_SWIFT_FATAL_DIAGNOSTIC_FLAGS
    "-Werror AvailabilityUnrecognizedName"
    "-Werror ExistentialAny"
    "-Werror ImplementationOnlyDeprecated"
    "-Werror InconsistentImportAccess"
    "-Werror ModuleSelfImport"
    "-Werror NoUsage"
    "-Werror NoUseUnstructuredThrowingTask"
    "-Werror OptionObsoletedByModuleSelectors"
    "-Werror ResultBuilderMethods"
    "-Werror SPIImportIgnored"
    "-Werror StringInterpolationConformance"
    "-Werror UnavailableSendableConformance"
    "-Werror UnnecessaryEffectMarker"
    "-Werror UnsupportedScopedImport"
    "-Werror UselessAvailabilityCheck"
    "-Werror UselessConditionalStatement"
    ${WEBKIT_SWIFT_MEMORY_SAFETY_ERROR_FLAGS}
)

# Mirrors CommonBase.xcconfig's OTHER_SWIFT_FLAGS, so the importer's visibility matches the C++ compiles'.
set(WEBKIT_SWIFT_CLANG_IMPORTER_FLAGS
    "-Xcc -fvisibility-inlines-hidden"
    "-Xcc -fvisibility=hidden"
)

# Avoid failing due to a nested process sandbox (e.g. when building from an agent session).
# Xcode does not do this by default.
set(WEBKIT_SWIFT_MACRO_FLAGS
    -disable-sandbox
)

# Mirrors -Xfrontend -disable-round-trip-debug-types in CommonBase.xcconfig's OTHER_SWIFT_FLAGS.
# An asserts swiftc aborts in IRGenDebugInfo getMangledName on a captured mutable variable of a
# namespaced C++ type such as IPC.Connection.
# FIXME(rdar://189511928, rdar://189512247): remove when both are resolved.
set(WEBKIT_SWIFT_DEBUG_INFO_FLAGS
    "-Xfrontend -disable-round-trip-debug-types"
)

set(WEBKIT_SWIFT_CONCURRENCY_FLAGS
    "-default-isolation nonisolated"
    -strict-concurrency=complete
)

# Per-target flag sets

set(WEBKIT_SWIFT_CXX_INTEROP_FLAGS
    "-Xcc -std=c++2b"
    -cxx-interoperability-mode=default
)

# Apply the global set

webkit_add_swift_options(
    ${WEBKIT_SWIFT_LANGUAGE_FLAGS}
    ${WEBKIT_SWIFT_UPCOMING_FEATURE_FLAGS}
    ${WEBKIT_SWIFT_CONCURRENCY_FLAGS}
    ${WEBKIT_SWIFT_FATAL_DIAGNOSTIC_FLAGS}
    ${WEBKIT_SWIFT_CLANG_IMPORTER_FLAGS}
    ${WEBKIT_SWIFT_MACRO_FLAGS}
    ${WEBKIT_SWIFT_DEBUG_INFO_FLAGS}
)

# Applies the flags that depend on the Swift compiler's version. CMake knows the version only after
# enable_language(Swift), which CMakeLists.txt calls after including this file, so it calls this function right after.
function(webkit_add_swift_compiler_version_options)
    # The Apple ports always use the experimental features and memory safety flags, as Xcode does. Other ports use
    # them from Swift 6.4: with them, Swift 6.3 can't import the MSVC C++ library's std::optional on Windows.
    if (APPLE OR CMAKE_Swift_COMPILER_VERSION VERSION_GREATER_EQUAL 6.4)
        webkit_add_swift_options(
            ${WEBKIT_SWIFT_EXPERIMENTAL_FEATURE_FLAGS}
            ${WEBKIT_SWIFT_MEMORY_SAFETY_FLAGS}
        )
    endif ()

    # Enable the experimental SuppressedAssociatedTypes feature only before Swift 6.4, as CommonBase.xcconfig
    # does for the 26.x SDKs. Later Swift versions deprecate it in favor of SE-503, which
    # SuppressedAssociatedTypesWithDefaults enables. Every port needs it before Swift 6.4, as WTF's Swift
    # suppresses Copyable on an associated type.
    if (CMAKE_Swift_COMPILER_VERSION VERSION_LESS 6.4)
        webkit_add_swift_options("-enable-experimental-feature SuppressedAssociatedTypes")
    endif ()

    # Treat these warnings as errors only from Swift 6.4, as CommonBase.xcconfig does for SDKs that ship it. Swift 6.3
    # lacks the `@diagnose` attribute that silences intended DeprecatedDeclaration and UnusedImportAccess warnings,
    # needs `var` bindings in some places (rdar://170907318), still enables SuppressedAssociatedTypes (flagged by
    # OldSuppressedAssociatedTypes), and warns about declarations it can't import in headers WebKit can't change,
    # such as the MSVC C++ library's <span>. Swift 6.3 doesn't recognize ImplicitStrongCapture.
    if (CMAKE_Swift_COMPILER_VERSION VERSION_GREATER_EQUAL 6.4)
        webkit_add_swift_options(
            "-Werror ClangDeclarationImport"
            "-Werror DeprecatedDeclaration"
            "-Werror ImplicitStrongCapture"
            "-Werror OldSuppressedAssociatedTypes"
            "-Werror UnusedImportAccess"
            "-Werror VariableNeverMutated"
        )
    endif ()

    # Treat these warnings as errors only from Swift 6.5, as CommonBase.xcconfig does for SDKs that ship it.
    # Earlier Swift versions don't recognize these diagnostic groups and would emit UnknownWarningGroup warnings.
    if (CMAKE_Swift_COMPILER_VERSION VERSION_GREATER_EQUAL 6.5)
        webkit_add_swift_options(
            "-Werror PublicImportOfProjectInternalModule"
            "-Werror UnavailableOverride"
            "-Werror UnstableGlobalActorShared"
        )
    endif ()
endfunction()

webkit_add_swift_options(
    "-module-cache-path ${CMAKE_BINARY_DIR}/SwiftModuleCache"
    # Needed because WebKit's modules are marked [system].
    -track-system-dependencies
)
set_property(DIRECTORY "${CMAKE_BINARY_DIR}" APPEND PROPERTY
    ADDITIONAL_CLEAN_FILES "${CMAKE_BINARY_DIR}/SwiftModuleCache")

# An object-library WTF has no libWTF to link, so keep importers of its Swift module from autolinking one.
if (WTF_LIBRARY_TYPE STREQUAL "OBJECT")
    webkit_add_swift_options("-Xfrontend -disable-autolink-library -Xfrontend WTF")
endif ()

# Ninja tricks compilers into turning off color support. See the matching clang
# flags in WebKitCompilerFlags.cmake.
if (CMAKE_GENERATOR STREQUAL "Ninja")
    webkit_add_swift_options(-color-diagnostics)
endif ()

if (APPLE)
    webkit_add_swift_options(
        -explicit-module-build
        # Reuse the previous build's dependency scan, revalidated against its
        # inputs, instead of rescanning from scratch: the WebKit target's scan
        # reads ~16K files and takes ~14 s, on every rebuild of its Swift module.
        -incremental-dependency-scan
    )
    cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _webkit_add_discard_swift_dependency_scans_target)

    webkit_add_swift_options(
        # Needed for compatibility with modules in the (internal) SDK:
        # https://bugs.webkit.org/show_bug.cgi?id=312083
        "-Xcc -fexperimental-bounds-safety-attributes"
        "-Xcc -fexperimental-late-parse-attributes"
    )

    if (USE_APPLE_INTERNAL_SDK)
        webkit_add_swift_options(
            "-Xcc -I${WebKitAdditions_FRAMEWORK_HEADERS_DIR}"
        )
    endif ()

    webkit_add_swift_options(
        "$<$<AND:$<COMPILE_LANGUAGE:Swift>,$<CONFIG:Debug>>:-enable-batch-mode>"
    )
else ()
    webkit_add_swift_options(
        "-Xcc -fmodules-validate-system-headers"
        # No WebKit Swift code uses Regex: do not link _StringProcessing and
        # _RegexParser into every process.
        "-Xfrontend -disable-implicit-string-processing-module-import"
    )

    # Link the Swift runtime into libWPEWebKit. Needs lib/swift_static in the toolchain.
    option(USE_SWIFT_STATIC_STDLIB "Link the Swift runtime statically" OFF)
    if (USE_SWIFT_STATIC_STDLIB)
        # The last -resource-dir wins: use swift_static next to the one in the Swift flags.
        if (NOT SWIFT_STATIC_RESOURCE_DIR AND "${CMAKE_Swift_FLAGS} ${CMAKE_Swift_FLAGS_INIT}" MATCHES "-resource-dir[ =]([^ ]+)")
            set(SWIFT_STATIC_RESOURCE_DIR "${CMAKE_MATCH_1}_static")
        endif ()
        add_link_options("$<$<LINK_LANGUAGE:Swift>:-static-stdlib>")
        if (SWIFT_STATIC_RESOURCE_DIR)
            add_link_options("$<$<LINK_LANGUAGE:Swift>:SHELL:-resource-dir ${SWIFT_STATIC_RESOURCE_DIR}>")
        endif ()
    endif ()
endif ()

# Mount amended copies of two of the Swift SDK's module maps (SDKROOT/usr/share) for
# the clang importer. Every Swift target gets them, as every one builds the modules
# they declare. See generate-windows-modulemap-overlay.py for how they're mounted.
#
# FIXME(rdar://185507163): vcruntime.modulemap wraps the MSVC STL in a clang module,
# but its `std` module names only two of the STL's __msvc_*.hpp internal headers. Each
# of the others is compiled into whichever module includes it first, so other modules
# can't see what it declares, e.g. std::views::transform from __msvc_ranges_to.hpp.
#
# FIXME(https://github.com/swiftlang/swift/issues/95098): Since Swift 6.4,
# winsdk_um.modulemap declares <sdkddkver.h> but not <windef.h>, so a module that
# includes <windows.h> can't see what <windef.h> declares, e.g. HWND.
function(_webkit_add_windows_modulemap_overlay)
    cmake_path(CONVERT "$ENV{SDKROOT}" TO_CMAKE_PATH_LIST _swift_sdkroot)
    cmake_path(CONVERT "$ENV{VCToolsInstallDir}" TO_CMAKE_PATH_LIST _vc_tools_dir)
    # Both variables usually end in a separator; APPEND doesn't double it.
    cmake_path(APPEND _swift_sdkroot usr share vcruntime.modulemap OUTPUT_VARIABLE _sdk_vcruntime_mm)
    cmake_path(APPEND _swift_sdkroot usr share winsdk_um.modulemap OUTPUT_VARIABLE _sdk_winsdk_mm)
    cmake_path(APPEND _vc_tools_dir include OUTPUT_VARIABLE _msvc_include_dir)
    if (_swift_sdkroot AND _vc_tools_dir AND EXISTS "${_sdk_vcruntime_mm}")
        # Newer Swift SDKs have no winsdk_um.modulemap; they split it into um.modulemap and shared.modulemap.
        set(_winsdk_mm_args)
        if (EXISTS "${_sdk_winsdk_mm}")
            set(_winsdk_mm_args --winsdk-modulemap "${_sdk_winsdk_mm}")
        endif ()
        # CONFIGURE_DEPENDS ensures this is rerun if VC changes its header set
        # (subject to some known limitations of that cmake feature)
        file(GLOB _msvc_internal_headers CONFIGURE_DEPENDS # NOLINT
            RELATIVE "${_msvc_include_dir}"
            "${_msvc_include_dir}/__msvc_*.hpp")
        execute_process(
            COMMAND "${Python_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/Tools/Scripts/swift/generate-windows-modulemap-overlay.py"
                --vcruntime-modulemap "${_sdk_vcruntime_mm}"
                ${_winsdk_mm_args}
                --msvc-include-dir "${_msvc_include_dir}"
                --output-dir "${CMAKE_BINARY_DIR}/windows-modulemaps"
                --headers ${_msvc_internal_headers}
            OUTPUT_VARIABLE _vfs_overlay
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_VARIABLE _error
            RESULT_VARIABLE _result)
    else ()
        set(_result 1)
        set(_error "no readable ${_sdk_vcruntime_mm}")
    endif ()
    if (NOT _result EQUAL 0)
        message(WARNING "Could not generate the amended Windows module maps for the Swift clang importer (SDKROOT='$ENV{SDKROOT}', VCToolsInstallDir='$ENV{VCToolsInstallDir}'); Swift C++ interop will likely fail to import WTF headers.\n${_error}")
    elseif (_vfs_overlay)
        webkit_add_swift_options("-Xcc -ivfsoverlay -Xcc ${_vfs_overlay}")
    endif ()
endfunction()

if (WIN32)
    _webkit_add_windows_modulemap_overlay()
endif ()
