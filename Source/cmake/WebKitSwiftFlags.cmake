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
    "-Werror ExistentialAny"
    "-Werror InconsistentImportAccess"
    "-Werror NoUsage"
    "-Werror NoUseUnstructuredThrowingTask"
    "-Werror UnnecessaryEffectMarker"
    ${WEBKIT_SWIFT_MEMORY_SAFETY_ERROR_FLAGS}
)

set(WEBKIT_SWIFT_CLANG_IMPORTER_FLAGS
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

# Embedded Swift: every Swift compile, and with it the C++ header emission (the same swiftc job), compiles in
# Embedded mode, which links no Swift runtime library (see the WebKit target's link in Source/WebKit/CMakeLists.txt).
if (USE_SWIFT_EMBEDDED)
    webkit_add_swift_options("-enable-experimental-feature Embedded")
endif ()

# Mounts the toolchain's glibc and libstdc++ module maps for Embedded Swift compiles, and gives them a module cache
# of their own. It runs the Swift compiler, which CMakeLists.txt knows only after this file, so it calls this function
# once it does.
#
# FIXME: In Embedded mode the Swift frontend does not mount the glibc and libstdc++ module maps it mounts in the
# standard mode on Linux, so the Clang importer sees libstdc++ as textual headers of WTF's modules. This overlay
# mounts the ones a standard-mode compile of an empty file reports. Remove it once Embedded Swift mounts them itself.
function(webkit_add_swift_embedded_clang_overlay)
    if (NOT USE_SWIFT_EMBEDDED)
        return ()
    endif ()

    set(_dir "${CMAKE_BINARY_DIR}/SwiftEmbeddedModuleMaps")
    file(MAKE_DIRECTORY "${_dir}")
    file(WRITE "${_dir}/empty.swift" "")
    string(JSON _swift_triple GET "${WEBKIT_SWIFT_TARGET_INFO}" "target" "triple")
    set(_sdk_flags "")
    if (CMAKE_SYSROOT)
        set(_sdk_flags -sdk "${CMAKE_SYSROOT}")
    endif ()
    execute_process(
        COMMAND "${ORIGINAL_Swift_COMPILER}" -typecheck -parse-as-library -target "${_swift_triple}" ${_sdk_flags}
            -cxx-interoperability-mode=default -module-cache-path "${_dir}/ModuleCache"
            -Xfrontend -dump-clang-diagnostics "${_dir}/empty.swift"
        WORKING_DIRECTORY "${_dir}"
        OUTPUT_VARIABLE _dump
        ERROR_VARIABLE _dump
        RESULT_VARIABLE _result
    )
    if (NOT _result EQUAL 0)
        message(FATAL_ERROR "USE_SWIFT_EMBEDDED: could not read the Swift compiler's Clang importer setup:\n${_dump}")
    endif ()

    # The toolchain's own files: glibc's module map and umbrella header, and libstdc++'s umbrella header.
    set(_roots "")
    string(REGEX MATCHALL "mapping real file '[^']+' to virtual file '[^']+'" _mappings "${_dump}")
    foreach (_mapping IN LISTS _mappings)
        string(REGEX MATCH "^mapping real file '([^']+)' to virtual file '([^']+)'$" _ "${_mapping}")
        string(APPEND _roots "    { \"name\": \"${CMAKE_MATCH_2}\", \"type\": \"file\", \"external-contents\": \"${CMAKE_MATCH_1}\" },\n")
    endforeach ()

    # libstdc++'s module map, which the frontend generates from the toolchain's libstdcxx.modulemap and the headers
    # this libstdc++ has.
    set(_libstdcxx_header_regex "clang importer overriding file '([^']+/module\\.modulemap)' with the following contents:\n")
    string(REGEX MATCH "${_libstdcxx_header_regex}" _libstdcxx_header "${_dump}")
    if (NOT _mappings OR NOT _libstdcxx_header)
        message(FATAL_ERROR "USE_SWIFT_EMBEDDED: the Swift compiler reported no glibc or libstdc++ module map:\n${_dump}")
    endif ()
    set(_libstdcxx_virtual_path "${CMAKE_MATCH_1}")
    string(FIND "${_dump}" "${_libstdcxx_header}" _start)
    string(LENGTH "${_libstdcxx_header}" _length)
    math(EXPR _start "${_start} + ${_length}")
    string(SUBSTRING "${_dump}" ${_start} -1 _libstdcxx_modulemap)
    string(FIND "${_libstdcxx_modulemap}" "\n}\n" _end)
    math(EXPR _end "${_end} + 3")
    string(SUBSTRING "${_libstdcxx_modulemap}" 0 ${_end} _libstdcxx_modulemap)
    file(CONFIGURE OUTPUT "${_dir}/libstdcxx.modulemap" CONTENT "${_libstdcxx_modulemap}" @ONLY)
    string(APPEND _roots "    { \"name\": \"${_libstdcxx_virtual_path}\", \"type\": \"file\", \"external-contents\": \"${_dir}/libstdcxx.modulemap\" }\n")

    set(_overlay "${_dir}/vfs-overlay.yaml")
    file(CONFIGURE OUTPUT "${_overlay}"
        CONTENT "{\n  \"version\": 0,\n  \"use-external-names\": true,\n  \"roots\": [\n${_roots}  ]\n}\n" @ONLY)
    webkit_add_swift_options("-Xcc -ivfsoverlay -Xcc ${_overlay}")

    # FIXME: -ivfsoverlay is not part of the Clang module context hash, so modules built without these maps would be
    # reused. Key the cache on the overlay's contents. Remove this with the overlay.
    string(SHA256 _overlay_hash "${_roots}${_libstdcxx_modulemap}")
    string(SUBSTRING "${_overlay_hash}" 0 16 _overlay_hash)
    webkit_add_swift_options("-module-cache-path ${CMAKE_BINARY_DIR}/SwiftModuleCache/Embedded-${_overlay_hash}")
endfunction()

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

        # Enable the experimental SuppressedAssociatedTypes feature only before Swift 6.4, as CommonBase.xcconfig
        # does for the 26.x SDKs. Later Swift versions deprecate it in favor of SE-503, which
        # SuppressedAssociatedTypesWithDefaults enables.
        if (CMAKE_Swift_COMPILER_VERSION VERSION_LESS 6.4)
            webkit_add_swift_options("-enable-experimental-feature SuppressedAssociatedTypes")
        endif ()
    endif ()

    # Treat these warnings as errors only from Swift 6.4, as CommonBase.xcconfig does for SDKs that ship it. Swift 6.3
    # lacks the `@diagnose` attribute that silences intended DeprecatedDeclaration and UnusedImportAccess warnings,
    # needs `var` bindings in some places (rdar://170907318), and warns about declarations it can't import in headers
    # WebKit can't change, such as the MSVC C++ library's <span>.
    if (CMAKE_Swift_COMPILER_VERSION VERSION_GREATER_EQUAL 6.4)
        webkit_add_swift_options(
            "-Werror ClangDeclarationImport"
            "-Werror DeprecatedDeclaration"
            "-Werror UnusedImportAccess"
            "-Werror VariableNeverMutated"
        )
    endif ()
endfunction()

if (NOT USE_SWIFT_EMBEDDED)
    webkit_add_swift_options("-module-cache-path ${CMAKE_BINARY_DIR}/SwiftModuleCache")
endif ()
webkit_add_swift_options(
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
endif ()
