# This file is for macros that are used by multiple projects. If your macro is
# exclusively needed in only one subdirectory of Source (e.g. only needed by
# WebCore), then put it there instead.

# Translates a definition list into one Swift can be given.
#
#   FOO       -> -DFOO       for every language (already valid Swift)
#   FOO=1     -> -DFOO       for every language
#   FOO=<any> -> -DFOO=<any> for the C family, nothing for Swift
#
function(_webkit_definitions_for_swift _outvar)
    set(_defs "")
    foreach (_def IN LISTS ARGN)
        if (NOT _def MATCHES "=")
            list(APPEND _defs "${_def}")
        elseif (_def MATCHES "^([^=]+)=1$")
            list(APPEND _defs "${CMAKE_MATCH_1}")
        else ()
            list(APPEND _defs "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:${_def}>")
        endif ()
    endforeach ()
    set(${_outvar} ${_defs} PARENT_SCOPE)
endfunction()

# Wrapper for target_compile_definitions() for targets that have (or interface)
# Swift sources.
function(webkit_target_compile_definitions _target _scope)
    _webkit_definitions_for_swift(_defs ${ARGN})
    if (_defs)
        target_compile_definitions(${_target} ${_scope} ${_defs})
    endif ()
endfunction()

# Wrapper for add_compile_definitions for targets that have (or interface)
# Swift sources. Directory-scoped counterpart to the above.
#
# Value-assigned definitions still reach the clang importer: they stay in
# COMPILE_DEFINITIONS, where _webkit_cxx_preprocessor_definitions picks them up
# for _WEBKIT_COMPUTE_SWIFT_SHARED_CLANG_FLAGS' -Xcc set.
function(webkit_add_compile_definitions)
    _webkit_definitions_for_swift(_defs ${ARGN})
    if (_defs)
        add_compile_definitions(${_defs})
    endif ()
endfunction()

# Rewrites an already-configured target's INTERFACE_COMPILE_DEFINITIONS the same
# way webkit_target_compile_definitions would have, useful for vendored code we
# do not want to touch.
function(webkit_scope_target_interface_definitions _target)
    if (NOT TARGET ${_target})
        return ()
    endif ()
    get_target_property(_interface_defs ${_target} INTERFACE_COMPILE_DEFINITIONS)
    if (NOT _interface_defs)
        return ()
    endif ()
    _webkit_definitions_for_swift(_defs ${_interface_defs})
    set_property(TARGET ${_target} PROPERTY INTERFACE_COMPILE_DEFINITIONS ${_defs})
endfunction()

# Wraps a list of C-family compiler options so they never reach the Swift compile
# line. Intended for pkg-config CFLAGS, which the Find*.cmake modules copy into
# imported targets' INTERFACE_COMPILE_OPTIONS.
function(WEBKIT_SCOPE_OPTIONS_TO_NON_SWIFT _outvar)
    set(_takes_path -isystem -iquote -idirafter -isysroot -include -imacros
                    -iframework -I -L -F -Xpreprocessor)
    set(_scoped "")
    set(_pending "")
    foreach (_opt IN LISTS ARGN)
        if (_pending)
            list(APPEND _scoped "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:SHELL:${_pending} ${_opt}>")
            set(_pending "")
        elseif (_opt IN_LIST _takes_path)
            set(_pending "${_opt}")
        else ()
            list(APPEND _scoped "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:${_opt}>")
        endif ()
    endforeach ()
    if (_pending)
        list(APPEND _scoped "$<$<NOT:$<COMPILE_LANGUAGE:Swift>>:${_pending}>")
    endif ()
    set(${_outvar} ${_scoped} PARENT_SCOPE)
endfunction()

# Rewrites an already-configured target's INTERFACE_COMPILE_OPTIONS the way
# WEBKIT_SCOPE_OPTIONS_TO_NON_SWIFT would have. For targets we do not build
# ourselves and so cannot filter on the way in.
function(webkit_scope_target_interface_options _target)
    if (NOT TARGET ${_target})
        return ()
    endif ()
    get_target_property(_interface_opts ${_target} INTERFACE_COMPILE_OPTIONS)
    if (NOT _interface_opts)
        return ()
    endif ()
    WEBKIT_SCOPE_OPTIONS_TO_NON_SWIFT(_scoped_opts ${_interface_opts})
    set_property(TARGET ${_target} PROPERTY INTERFACE_COMPILE_OPTIONS ${_scoped_opts})
endfunction()

# Wrapper for pkg_check_modules() that prevents options C compiler-only options
# from reaching swiftc.
macro(webkit_pkg_check_modules _prefix)
    pkg_check_modules(${_prefix} ${ARGN})
    webkit_scope_target_interface_options(PkgConfig::${_prefix})
endmacro()

macro(WEBKIT_COMPUTE_SOURCES _framework)
    set(_derivedSourcesPath ${${_framework}_DERIVED_SOURCES_DIR})
    # This is a macro, so don't pick up the list files of an earlier call.
    unset(_sourceListFileTruePaths)

    foreach (_sourcesListFile IN LISTS ${_framework}_UNIFIED_SOURCE_LIST_FILES)
      if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sourcesListFile}")
          set(_sourcesListInput "${CMAKE_CURRENT_SOURCE_DIR}/${_sourcesListFile}")
          set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_sourcesListInput}")
      else ()
          set(_sourcesListInput "${_derivedSourcesPath}/${_sourcesListFile}")
      endif ()
      if (${_framework}_UNIFIED_SOURCE_EXCLUDES)
          file(STRINGS "${_sourcesListInput}" _allLines)
          set(_filtered "")
          foreach (_line IN LISTS _allLines)
              set(_skip FALSE)
              foreach (_pattern IN LISTS ${_framework}_UNIFIED_SOURCE_EXCLUDES)
                  if (_line MATCHES "${_pattern}")
                      set(_skip TRUE)
                      break ()
                  endif ()
              endforeach ()
              if (NOT _skip)
                  string(APPEND _filtered "${_line}\n")
              endif ()
          endforeach ()
          file(WRITE "${_derivedSourcesPath}/${_sourcesListFile}" "${_filtered}")
      else ()
          configure_file("${_sourcesListInput}" "${_derivedSourcesPath}/${_sourcesListFile}" COPYONLY)
      endif ()
      message(STATUS "Using source list file: ${_sourcesListFile}")

      list(APPEND _sourceListFileTruePaths "${_derivedSourcesPath}/${_sourcesListFile}")
    endforeach ()

    set(gusb_args --derived-sources-path ${_derivedSourcesPath} --source-tree-path ${CMAKE_CURRENT_SOURCE_DIR})
    list(APPEND gusb_args --ignore-header-groups)
    # Distinguishes the bundles of targets that share a derived sources directory.
    if (DEFINED ${_framework}_UNIFIED_SOURCE_BUNDLE_PREFIX)
        list(APPEND gusb_args --bundle-filename-prefix ${${_framework}_UNIFIED_SOURCE_BUNDLE_PREFIX})
    endif ()
    # Windows needs a larger bundle size because that helps keep WebCore.lib's size below the 4GB maximum in debug builds.
    if (MSVC AND ${_framework} STREQUAL "WebCore" AND ${_framework}_LIBRARY_TYPE STREQUAL "STATIC")
        list(APPEND gusb_args --max-bundle-size 16)
    endif ()
    if (${_framework} STREQUAL "WebCore")
        list(APPEND gusb_args --dense-bundle-filter "JS*=JSBindings" --dense-bundle-filter "bindings/*=JSBindings")
    endif ()
    if (DEFINED WEBKIT_MAX_BUNDLE_SIZE)
        list(APPEND gusb_args --max-bundle-size ${WEBKIT_MAX_BUNDLE_SIZE} --enforce-cost)
    endif ()

    if (ENABLE_UNIFIED_BUILDS)
        # One pass generates the bundles (stdout = files to compile) and writes the
        # bundled member list to a side file via --print-bundled-sources, plus the
        # standalone ARC sources via --print-arc-sources.
        set(_bundledSourcesFile "${CMAKE_CURRENT_BINARY_DIR}/${_framework}BundledSources.txt")
        set(_arcSourcesFile "${CMAKE_CURRENT_BINARY_DIR}/${_framework}ARCSources.txt")

        # Reuse previous bundle results when the script, arguments, and source lists are unchanged.
        file(SHA256 "${WTF_SCRIPTS_DIR}/generate-unified-source-bundles.py" _gusbKey)
        string(APPEND _gusbKey ";${gusb_args};${_sourceListFileTruePaths}")
        foreach (_sourcesListTruePath IN LISTS _sourceListFileTruePaths)
            file(SHA256 "${_sourcesListTruePath}" _sourcesListHash)
            string(APPEND _gusbKey ";${_sourcesListHash}")
        endforeach ()
        string(SHA256 _gusbKey "${_gusbKey}")
        set(_gusbKeyFile "${CMAKE_CURRENT_BINARY_DIR}/${_framework}UnifiedSources.key")
        set(_gusbOutputFile "${CMAKE_CURRENT_BINARY_DIR}/${_framework}UnifiedSources.txt")
        set(_gusbReused FALSE)
        if (EXISTS "${_gusbKeyFile}" AND EXISTS "${_gusbOutputFile}" AND EXISTS "${_bundledSourcesFile}" AND EXISTS "${_arcSourcesFile}")
            file(READ "${_gusbKeyFile}" _gusbPreviousKey)
            if (_gusbPreviousKey STREQUAL _gusbKey)
                file(READ "${_gusbOutputFile}" _outputTmp)
                set(_gusbReused TRUE)
                foreach (_file IN LISTS _outputTmp)
                    if (IS_ABSOLUTE "${_file}")
                        set(_gusbOutputPath "${_file}")
                    elseif (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_file}")
                        continue ()
                    else ()
                        set(_gusbOutputPath "${_derivedSourcesPath}/${_file}")
                    endif ()
                    if (NOT EXISTS "${_gusbOutputPath}")
                        set(_gusbReused FALSE)
                        break ()
                    endif ()
                endforeach ()
                if (_gusbReused)
                    # Derived vs. source-tree resolution isn't in the key; verify each member
                    # still lives where the cached list expects it.
                    file(STRINGS "${_bundledSourcesFile}" _cachedMembers)
                    foreach (_member IN LISTS _cachedMembers)
                        if (IS_ABSOLUTE "${_member}")
                            file(RELATIVE_PATH _relative "${_derivedSourcesPath}" "${_member}")
                            if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_relative}")
                                set(_gusbReused FALSE)
                                break ()
                            endif ()
                        elseif (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_member}")
                            set(_gusbReused FALSE)
                            break ()
                        endif ()
                    endforeach ()
                endif ()
            endif ()
        endif ()

        if (NOT _gusbReused)
            file(REMOVE "${_gusbKeyFile}")
            execute_process(COMMAND ${Python_EXECUTABLE} ${WTF_SCRIPTS_DIR}/generate-unified-source-bundles.py
                ${gusb_args}
                --print-bundled-sources "${_bundledSourcesFile}"
                --print-arc-sources "${_arcSourcesFile}"
                ${_sourceListFileTruePaths}
                RESULT_VARIABLE _resultTmp
                OUTPUT_VARIABLE _outputTmp)

            if (${_resultTmp})
                 message(FATAL_ERROR "generate-unified-source-bundles.py exited with non-zero status, exiting")
            endif ()
            file(WRITE "${_gusbOutputFile}" "${_outputTmp}")
            file(WRITE "${_gusbKeyFile}" "${_gusbKey}")
        endif ()
        unset(_gusbKey)
        unset(_gusbPreviousKey)
        unset(_gusbOutputPath)
        unset(_gusbReused)
        unset(_cachedMembers)

        # Member sources folded into bundles: compiled via the bundle, so mark header-only.
        file(STRINGS "${_bundledSourcesFile}" _bundledSources)
        foreach (_sourceFileTmp IN LISTS _bundledSources)
            set_source_files_properties(${_sourceFileTmp} PROPERTIES HEADER_FILE_ONLY ON)
            list(APPEND ${_framework}_HEADERS ${_sourceFileTmp})
        endforeach ()
        unset(_sourceFileTmp)

        file(STRINGS "${_arcSourcesFile}" _arcSources)
        foreach (_file IN LISTS _outputTmp)
            set(_isARCSource OFF)
            if (_file MATCHES "-ARC\\.mm$" OR _file IN_LIST _arcSources)
                set(_isARCSource ON)
            endif ()
            # Disambiguate top-level generated sources in DerivedSources vs top-level regular sources.
            get_filename_component(_fileDir "${_file}" DIRECTORY)
            if (NOT _fileDir AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_file}")
                set(_file "${_derivedSourcesPath}/${_file}")
            endif ()
            if (_file MATCHES "\\.c$")
                list(APPEND ${_framework}_C_SOURCES ${_file})
            elseif (_isARCSource)
                # generate-unified-source-bundles.rb emits *-ARC.mm and *-nonARC.mm bundles based
                # on @nonARC annotations in Sources*.txt. The ARC bundles, and @no-unify sources
                # not annotated @nonARC, compile in a separate OBJECT library so the OBJCXX
                # precompiled header agrees on -fobjc-arc.
                list(APPEND ${_framework}_ARC_SOURCES ${_file})
            else ()
                list(APPEND ${_framework}_SOURCES ${_file})
            endif ()
        endforeach ()

        unset(_isARCSource)
        unset(_arcSources)
        unset(_resultTmp)
        unset(_outputTmp)
    else ()
        set(_arcSourcesFile "${CMAKE_CURRENT_BINARY_DIR}/${_framework}NonUnifiedARCSources.txt")
        execute_process(COMMAND ${Python_EXECUTABLE} ${WTF_SCRIPTS_DIR}/generate-unified-source-bundles.py
            ${gusb_args}
            "--print-all-sources"
            --print-arc-sources "${_arcSourcesFile}"
            ${_sourceListFileTruePaths}
            RESULT_VARIABLE _resultTmp
            OUTPUT_VARIABLE _outputTmp)

        if (${_resultTmp})
             message(FATAL_ERROR "generate-unified-source-bundles.py exited with non-zero status, exiting")
        endif ()

        # Without bundles there is no *-ARC.mm to key off, so take the @nonARC
        # annotations straight from the source lists to keep the ARC sources in the
        # OBJECT library whose OBJCXX precompiled header agrees on -fobjc-arc.
        file(STRINGS "${_arcSourcesFile}" _arcSources)
        foreach (_file IN LISTS _outputTmp)
            if (_file IN_LIST _arcSources)
                list(APPEND ${_framework}_ARC_SOURCES ${_file})
            else ()
                list(APPEND ${_framework}_SOURCES ${_file})
            endif ()
        endforeach ()
        unset(_resultTmp)
        unset(_outputTmp)
    endif ()
endmacro()

# Lists a target's plain sources for WEBKIT_COMPUTE_SOURCES except <target>_NO_UNIFY_SOURCES.
function(WEBKIT_ADD_UNIFIED_SOURCE_LIST _target)
    set(_sources ${${_target}_SOURCES})
    list(REMOVE_DUPLICATES _sources)
    set(_list "")
    foreach (_source IN LISTS _sources)
        if (NOT _source MATCHES "\\.(c|cc|cpp|mm)$" OR _source IN_LIST ${_target}_NO_UNIFY_SOURCES)
            continue ()
        endif ()
        set(_unify ON)
        foreach (_property COMPILE_DEFINITIONS COMPILE_FLAGS COMPILE_OPTIONS HEADER_FILE_ONLY INCLUDE_DIRECTORIES OBJECT_DEPENDS SKIP_PRECOMPILE_HEADERS)
            get_source_file_property(_value "${_source}" ${_property})
            if (NOT _value STREQUAL "NOTFOUND")
                set(_unify OFF)
            endif ()
        endforeach ()
        if (_unify)
            string(APPEND _list "${_source} @cost:16\n")
        endif ()
    endforeach ()
    file(CONFIGURE OUTPUT "${${_target}_DERIVED_SOURCES_DIR}/${_target}CMakeSources.txt" CONTENT "${_list}" @ONLY)
    set(${_target}_UNIFIED_SOURCE_LIST_FILES ${${_target}_UNIFIED_SOURCE_LIST_FILES} ${_target}CMakeSources.txt PARENT_SCOPE)
endfunction()

macro(WEBKIT_INCLUDE_CONFIG_FILES_IF_EXISTS)
    set(_file ${CMAKE_CURRENT_SOURCE_DIR}/Platform${PORT}.cmake)
    if (EXISTS ${_file})
        message(STATUS "Using platform-specific CMakeLists: ${_file}")
        include(${_file})
    else ()
        message(STATUS "Platform-specific CMakeLists not found: ${_file}")
    endif ()
endmacro()

# Append the given dependencies to the source file
macro(WEBKIT_ADD_SOURCE_DEPENDENCIES _source _deps)
    set(_tmp)
    get_source_file_property(_tmp ${_source} OBJECT_DEPENDS)
    if (NOT _tmp)
        set(_tmp "")
    endif ()

    foreach (f ${_deps})
        list(APPEND _tmp "${f}")
    endforeach ()

    set_source_files_properties(${_source} PROPERTIES OBJECT_DEPENDS "${_tmp}")
    unset(_tmp)
endmacro()

# Wrapper around enable_language(). Enabling a C-family language resets
# CMAKE_PCH_PROLOGUE to "#pragma clang system_header", which would hide
# warnings in prefix headers. A macro, because enable_language() must be
# called at file scope.
macro(WEBKIT_ENABLE_LANGUAGE)
    enable_language(${ARGN})
    set(CMAKE_PCH_PROLOGUE "")
endmacro()

# Wrapper around target_precompile_headers().
#
# Swift sources are unaffected: with CMP0157 NEW (set in the top-level
# CMakeLists.txt) the Swift link rule receives only object files, so the
# .pch is never passed to swiftc.
#
# Targets that mix ARC and non-ARC .mm split the ARC sources into a separate
# OBJECT library (see ${_framework}_ARC_SOURCES) so each gets a matching PCH.
#
# On ports where OBJC/OBJCXX are not enabled languages those clauses are no-ops.
function(WEBKIT_ADD_PREFIX_HEADER _target _header)
    cmake_parse_arguments(PARSE_ARGV 2 _PCH "PREFIX_NO_CODEGEN" "" "PREFIX_LANGUAGES")
    if (NOT _PCH_PREFIX_LANGUAGES)
        message(FATAL_ERROR "WEBKIT_ADD_PREFIX_HEADER(${_target}): PREFIX_LANGUAGES is required")
    endif ()
    string(JOIN "," _pch_genex_langs ${_PCH_PREFIX_LANGUAGES})
    target_precompile_headers(${_target} PRIVATE
        "$<$<COMPILE_LANGUAGE:${_pch_genex_langs}>:${CMAKE_CURRENT_SOURCE_DIR}/${_header}>")
    _WEBKIT_PCH_STUB_NO_TIMESTAMP(${_target} ${_PCH_PREFIX_LANGUAGES})
    _WEBKIT_ADD_PCH_OBJECT(${_target} ${ARGN})
endfunction()

# REUSE_FROM is only safe where producer and consumer compile flags match exactly.
# That fails on GCC (per-target BUILDING_* define -> -Werror=invalid-pch) and on
# ELF clang when an executable reuses a library PCH (-fPIE vs -fPIC). Fall back
# to a per-target prefix header on those ports.
function(WEBKIT_REUSE_PREFIX_HEADER _target _from _header)
    if (COMPILER_IS_CLANG AND APPLE)
        target_precompile_headers(${_target} REUSE_FROM ${_from})
    else ()
        WEBKIT_ADD_PREFIX_HEADER(${_target} ${_header} PREFIX_NO_CODEGEN ${ARGN})
    endif ()
endfunction()

function(_WEBKIT_ADD_PCH_OBJECT _target)
    if (NOT (COMPILER_IS_CLANG AND APPLE))
        return ()
    endif ()
    cmake_parse_arguments(PARSE_ARGV 1 _PO "PREFIX_NO_CODEGEN" "" "PREFIX_LANGUAGES")
    set(_stub_flags "-Xclang;-building-pch-with-obj")
    # Apple clang before 2100.3 omits the vtable of a prefix header class from the
    # translation unit that defines its key function under -fpch-debuginfo.
    if (NOT (CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 21.0.0.21000300))
        list(PREPEND _stub_flags "-fpch-debuginfo")
    endif ()
    if (NOT _PO_PREFIX_NO_CODEGEN AND USE_PCH_CODEGEN)
        list(PREPEND _stub_flags "-fpch-codegen")
    endif ()
    get_target_property(_pch_bin_dir ${_target} BINARY_DIR)
    list(FILTER _PO_PREFIX_LANGUAGES INCLUDE REGEX "^(CXX|OBJCXX)$")
    foreach (_pch_lang IN LISTS _PO_PREFIX_LANGUAGES)
        _WEBKIT_PCH_PATHS_FOR_LANGUAGE(${_pch_lang} _pch_src_ext _pch_stub_ext _pch_stem)
        set_property(SOURCE "${_pch_bin_dir}/CMakeFiles/${_target}.dir/${_pch_stem}.${_pch_stub_ext}"
            APPEND PROPERTY COMPILE_OPTIONS "${_stub_flags}")
        set(_pch_obj_src "${CMAKE_CURRENT_BINARY_DIR}/${_target}_pch_obj.${_pch_src_ext}")
        if (NOT EXISTS "${_pch_obj_src}")
            file(WRITE "${_pch_obj_src}" "// PCH object for ${_target} (${_pch_lang})\n")
        endif ()
        target_sources(${_target} PRIVATE "${_pch_obj_src}")
        set_source_files_properties("${_pch_obj_src}" PROPERTIES
            COMPILE_OPTIONS "-Xclang;-building-pch-with-obj;-fvisibility-inlines-hidden"
            SKIP_UNITY_BUILD_INCLUSION ON)
    endforeach ()
endfunction()

function(_WEBKIT_PCH_STUB_NO_TIMESTAMP _target)
    if (NOT COMPILER_IS_CLANG)
        return ()
    endif ()
    get_target_property(_pch_bin_dir ${_target} BINARY_DIR)
    foreach (_lang ${ARGN})
        _WEBKIT_PCH_PATHS_FOR_LANGUAGE(${_lang} _src_ext _stub_ext _pch_stem)
        set_property(SOURCE "${_pch_bin_dir}/CMakeFiles/${_target}.dir/${_pch_stem}.${_stub_ext}"
            APPEND PROPERTY COMPILE_OPTIONS "-Xclang;-fno-pch-timestamp")
    endforeach ()
endfunction()

macro(_WEBKIT_PCH_PATHS_FOR_LANGUAGE _lang _out_src_ext _out_stub_ext _out_pch_stem)
    if (${_lang} STREQUAL "OBJCXX")
        set(${_out_src_ext} "mm")
        set(${_out_stub_ext} "mm")
        set(${_out_pch_stem} "cmake_pch.objcxx.hxx")
    elseif (${_lang} STREQUAL "OBJC")
        set(${_out_src_ext} "m")
        set(${_out_stub_ext} "m")
        set(${_out_pch_stem} "cmake_pch.objc.h")
    elseif (${_lang} STREQUAL "C")
        set(${_out_src_ext} "c")
        set(${_out_stub_ext} "c")
        set(${_out_pch_stem} "cmake_pch.h")
    else ()
        set(${_out_src_ext} "cpp")
        set(${_out_stub_ext} "cxx")
        set(${_out_pch_stem} "cmake_pch.hxx")
    endif ()
endmacro()

function(WEBKIT_ADD_PREFIX_HEADER_WITH_PARENT _target _base_target _header _parent_header)
    if (COMPILER_IS_CLANG)
        string(JOIN "," _lang_genex ${ARGN})
        target_precompile_headers(${_target} PRIVATE
            "$<$<COMPILE_LANGUAGE:${_lang_genex}>:${CMAKE_CURRENT_SOURCE_DIR}/${_header}>")
        if (APPLE)
            # FIXME: Upstream clang does not appear to propagate parent-PCH state to consumers
            # of the child PCH (webkit.org/b/314763). Until that is root-caused, build the child
            # prefix as a standalone PCH on non-Apple clang; the child header #includes its parent.
            get_target_property(_chain_bin_dir ${_target} BINARY_DIR)
            foreach (_lang ${ARGN})
                _WEBKIT_PCH_PATHS_FOR_LANGUAGE(${_lang} _src_ext _stub_ext _pch_stem)
                set(_base_pch "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${_base_target}.dir/${_pch_stem}.pch")
                set(_chain_stub "${_chain_bin_dir}/CMakeFiles/${_target}.dir/${_pch_stem}.${_stub_ext}")
                set_source_files_properties(${_chain_stub} PROPERTIES
                    COMPILE_OPTIONS "-Xclang;-include-pch;-Xclang;${_base_pch}"
                    OBJECT_DEPENDS "${_base_pch}")
            endforeach ()
        endif ()
        _WEBKIT_PCH_STUB_NO_TIMESTAMP(${_target} ${ARGN})
        _WEBKIT_ADD_PCH_OBJECT(${_target} PREFIX_NO_CODEGEN PREFIX_LANGUAGES ${ARGN})
    else ()
        WEBKIT_ADD_PREFIX_HEADER(${_target} ${_parent_header} PREFIX_LANGUAGES ${ARGN})
    endif ()
endfunction()

function(WEBKIT_DEFINE_SUBTARGET _target _parent)
    add_library(${_target} OBJECT)
    target_sources(${_target} PRIVATE ${${_parent}_HEADERS} ${ARGN})
    target_include_directories(${_target} PRIVATE $<TARGET_PROPERTY:${_parent},INCLUDE_DIRECTORIES>)
    target_include_directories(${_target} SYSTEM PRIVATE ${${_parent}_SYSTEM_INCLUDE_DIRECTORIES})
    target_compile_definitions(${_target} PRIVATE ${_parent}_EXPORTS $<TARGET_PROPERTY:${_parent},COMPILE_DEFINITIONS>)
    target_compile_options(${_target} PRIVATE $<TARGET_PROPERTY:${_parent},COMPILE_OPTIONS>)
    target_link_libraries(${_target} PRIVATE $<TARGET_PROPERTY:${_parent},LINK_LIBRARIES>)
    if (${_parent}_DEPENDENCIES)
        add_dependencies(${_target} ${${_parent}_DEPENDENCIES})
    endif ()
endfunction()

macro(WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX _target _subtarget)
    # Subtargets claim sources first-match-wins, so define HEADER_GROUPS subtargets
    # before any DIRS subtarget whose directories overlap.
    cmake_parse_arguments(_arg "" "PREFIX;CHAIN_PARENT" "PREFIX_LANGUAGES;DIRS;HEADER_GROUPS" ${ARGN})
    if (${_target}_FINALIZED)
        message(FATAL_ERROR "WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX(${_target} ${_subtarget}) must be called before WEBKIT_FRAMEWORK(${_target})")
    endif ()
    if (NOT _arg_CHAIN_PARENT)
        set(_arg_CHAIN_PARENT ${_target})
    endif ()
    if (COMPILER_IS_CLANG AND NOT MSVC AND NOT CMAKE_DISABLE_PRECOMPILE_HEADERS)
        set(_src_exts)
        foreach (_lang IN LISTS _arg_PREFIX_LANGUAGES)
            _WEBKIT_PCH_PATHS_FOR_LANGUAGE(${_lang} _src_ext _stub_ext _pch_stem)
            list(APPEND _src_exts ${_src_ext})
        endforeach ()
        string(JOIN "|" _src_exts ${_src_exts})
        set(${_subtarget}_SOURCES ${${_target}_SOURCES})
        list(FILTER ${_subtarget}_SOURCES INCLUDE REGEX "\\.(${_src_exts})$")
        if (_arg_DIRS)
            string(JOIN "|" _dirs ${_arg_DIRS})
            list(FILTER ${_subtarget}_SOURCES INCLUDE REGEX "(^|[-/])(${_dirs})[-/]")
        endif ()
        if (_arg_HEADER_GROUPS)
            string(JOIN "|" _groups ${_arg_HEADER_GROUPS})
            list(FILTER ${_subtarget}_SOURCES INCLUDE REGEX "-header-(${_groups})\\.")
        endif ()
        if (${_subtarget}_SOURCES)
            list(REMOVE_ITEM ${_target}_SOURCES ${${_subtarget}_SOURCES})
            WEBKIT_DEFINE_SUBTARGET(${_subtarget} ${_target} ${${_subtarget}_SOURCES})
            set(_subobjects "$<FILTER:$<TARGET_OBJECTS:${_subtarget}>,EXCLUDE,\\.(g|p)ch$>")
            if (${_target}_LIBRARY_TYPE STREQUAL "SHARED" OR ${_target}_LIBRARY_TYPE STREQUAL "MODULE")
                set(_rsp "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/${_subtarget}.dir/$<CONFIG>/objects.rsp")
                file(GENERATE OUTPUT "${_rsp}" CONTENT "$<JOIN:${_subobjects},\n>")
                target_link_options(${_target} PRIVATE "@${_rsp}")
                set_property(TARGET ${_target} APPEND PROPERTY LINK_DEPENDS "${_subobjects};${_rsp}")
            else ()
                target_link_libraries(${_target} INTERFACE "${_subobjects}")
            endif ()
            WEBKIT_ADD_PREFIX_HEADER_WITH_PARENT(${_subtarget} ${_arg_CHAIN_PARENT} ${_arg_PREFIX} "" ${_arg_PREFIX_LANGUAGES})
        endif ()
    endif ()
    unset(_arg_CHAIN_PARENT)
    unset(_arg_PREFIX)
    unset(_arg_PREFIX_LANGUAGES)
    unset(_arg_DIRS)
    unset(_arg_HEADER_GROUPS)
endmacro()

macro(WEBKIT_FRAMEWORK_DECLARE _target)
    # add_library() without any source files triggers CMake warning
    # Addition of dummy "source" file does not result in any changes in generated build.ninja file
    add_library(${_target} ${${_target}_LIBRARY_TYPE} "${CMAKE_BINARY_DIR}/cmakeconfig.h")
endmacro()

macro(WEBKIT_LIBRARY_DECLARE _target)
    # add_library() without any source files triggers CMake warning
    # Addition of dummy "source" file does not result in any changes in generated build.ninja file
    add_library(${_target} ${${_target}_LIBRARY_TYPE} "${CMAKE_BINARY_DIR}/cmakeconfig.h")

    if (${_target}_LIBRARY_TYPE STREQUAL "OBJECT")
        list(APPEND ${_target}_INTERFACE_LIBRARIES "$<FILTER:$<TARGET_OBJECTS:${_target}>,EXCLUDE,\\.(g|p)ch$>")
        if (TARGET ${_target}_c)
            list(APPEND ${_target}_INTERFACE_LIBRARIES "$<FILTER:$<TARGET_OBJECTS:${_target}_c>,EXCLUDE,\\.(g|p)ch$>")
        endif ()
    endif ()
endmacro()

macro(WEBKIT_EXECUTABLE_DECLARE _target)
    add_executable(${_target} "${CMAKE_BINARY_DIR}/cmakeconfig.h")
endmacro()

# Private macro for setting the properties of a target.
macro(_WEBKIT_TARGET_SETUP _target _logical_name)
    if (USE_HEADER_MAPS)
        WEBKIT_ADD_HEADER_MAP(${_target}
            DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/${_target}-project-headers.hmap
            FILES ${${_target}_PROJECT_HEADERS}
            QUOTED BRACKETED
        )
        WEBKIT_ADD_HEADER_MAP(${_target}
            DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/${_target}-framework-headers.hmap
            FILES
                ${${_target}_PUBLIC_FRAMEWORK_HEADERS} ${${_target}_PUBLIC_HEADERS}
                ${${_target}_PRIVATE_FRAMEWORK_HEADERS} ${${_target}_PRIVATE_HEADERS}
            QUOTED BRACKETED
        )
        include_directories(BEFORE
            ${CMAKE_CURRENT_BINARY_DIR}/${_target}-project-headers.hmap
            ${CMAKE_CURRENT_BINARY_DIR}/${_target}-framework-headers.hmap
        )
        target_include_directories(${_target} BEFORE PUBLIC
            ${CMAKE_CURRENT_BINARY_DIR}/${_target}-framework-headers.hmap
        )
    endif ()
    target_include_directories(${_target} PUBLIC "$<BUILD_INTERFACE:${${_logical_name}_INCLUDE_DIRECTORIES}>")
    target_include_directories(${_target} SYSTEM PRIVATE "$<BUILD_INTERFACE:${${_logical_name}_SYSTEM_INCLUDE_DIRECTORIES}>")
    target_include_directories(${_target} PRIVATE "$<BUILD_INTERFACE:${${_logical_name}_PRIVATE_INCLUDE_DIRECTORIES}>")

    target_compile_definitions(${_target} PRIVATE "BUILDING_${_logical_name}")
    if (${_logical_name}_DEFINITIONS)
        target_compile_definitions(${_target} PUBLIC ${${_logical_name}_DEFINITIONS})
    endif ()
    if (${_logical_name}_PRIVATE_DEFINITIONS)
        target_compile_definitions(${_target} PRIVATE ${${_logical_name}_PRIVATE_DEFINITIONS})
    endif ()

    if (${_logical_name}_COMPILE_OPTIONS)
        target_compile_options(${_target} PRIVATE ${${_logical_name}_COMPILE_OPTIONS})
    endif ()

    if (${_logical_name}_LIBRARIES)
        target_link_libraries(${_target} PUBLIC ${${_logical_name}_LIBRARIES})
    endif ()
    if (${_logical_name}_PRIVATE_LIBRARIES)
        target_link_libraries(${_target} PRIVATE ${${_logical_name}_PRIVATE_LIBRARIES})
    endif ()

    if (${_logical_name}_DEPENDENCIES)
        add_dependencies(${_target} ${${_logical_name}_DEPENDENCIES})
    endif ()
endmacro()

macro(_WEBKIT_TARGET _target)
    set(${_target}_FINALIZED TRUE)
    if (CMAKE_GENERATOR MATCHES "Visual Studio")
        if (${_target}_C_SOURCES)
            add_library(${_target}_c OBJECT)
            target_sources(${_target}_c PRIVATE ${${_target}_C_SOURCES})

            _WEBKIT_TARGET_SETUP(${_target}_c ${_target})

            set_target_properties(${_target}_c PROPERTIES C_STANDARD 17)
            list(APPEND ${_target}_PRIVATE_LIBRARIES ${_target}_c)
        endif ()

        target_sources(${_target} PRIVATE
            ${${_target}_HEADERS}
            ${${_target}_SOURCES}
        )

        _WEBKIT_TARGET_SETUP(${_target} ${_target})
    else ()
        target_sources(${_target} PRIVATE
            ${${_target}_HEADERS}
            ${${_target}_SOURCES}
            ${${_target}_C_SOURCES}
        )

        _WEBKIT_TARGET_SETUP(${_target} ${_target})
    endif ()
endmacro()

macro(_WEBKIT_TARGET_ANALYZE _target)
    if (ClangTidy_EXE)
        set(_clang_path_and_options
            ${ClangTidy_EXE}
            # Include all non system headers
            --header-filter=.*
        )
        set_target_properties(${_target} PROPERTIES
            C_CLANG_TIDY "${_clang_path_and_options}"
            CXX_CLANG_TIDY "${_clang_path_and_options}"
        )
    endif ()

    if (IWYU_EXE)
        set(_iwyu_path_and_options
            ${IWYU_EXE}
            # Suggests the more concise syntax introduced in C++17
            -Xiwyu --cxx17ns
            # Tells iwyu to always keep these includes
            -Xiwyu --keep=**/config.h
        )
        if (MSVC)
            list(APPEND _iwyu_path_and_options --driver-mode=cl)
        endif ()
        set_target_properties(${_target} PROPERTIES
            CXX_INCLUDE_WHAT_YOU_USE "${_iwyu_path_and_options}"
        )
    endif ()
endmacro()

function(_WEBKIT_TARGET_LINK_FRAMEWORK_INTO target_name framework _public_frameworks_var _private_frameworks_var)
    set_property(GLOBAL PROPERTY ${framework}_LINKED_INTO ${target_name})

    get_property(_framework_public_frameworks GLOBAL PROPERTY ${framework}_FRAMEWORKS)
    foreach (dependency IN LISTS ${_framework_public_frameworks})
        set(${_public_frameworks_var} "${${_public_frameworks_var}};${dependency}" PARENT_SCOPE)
    endforeach ()

    get_property(_framework_private_frameworks GLOBAL PROPERTY ${framework}_PRIVATE_FRAMEWORKS)
    foreach (dependency IN LISTS _framework_private_frameworks)
        set(${_private_frameworks_var} "${${_private_frameworks_var}};${dependency}" PARENT_SCOPE)
        _WEBKIT_TARGET_LINK_FRAMEWORK_INTO(${target_name} ${dependency} ${_public_frameworks_var} ${_private_frameworks_var})
    endforeach ()
endfunction()

macro(_WEBKIT_FRAMEWORK_LINK_FRAMEWORK _target_name)
    # Set the public libraries before modifying them when determining visibility.
    set_property(GLOBAL PROPERTY ${_target_name}_PUBLIC_LIBRARIES ${${_target_name}_LIBRARIES})

    set(_public_frameworks)
    set(_private_frameworks)

    foreach (framework IN LISTS ${_target_name}_FRAMEWORKS)
        get_property(_linked_into GLOBAL PROPERTY ${framework}_LINKED_INTO)
        if (_linked_into)
            list(APPEND _public_frameworks ${_linked_into})
        elseif (${framework}_LIBRARY_TYPE STREQUAL "SHARED")
            list(APPEND _public_frameworks ${framework})
        else ()
            list(APPEND _private_frameworks ${framework})
        endif ()
    endforeach ()

    # Recurse into the dependent frameworks
    if (_private_frameworks)
        list(REMOVE_DUPLICATES _private_frameworks)
    endif ()
    if (${_target_name}_LIBRARY_TYPE STREQUAL "SHARED")
        set_property(GLOBAL PROPERTY ${_target_name}_LINKED_INTO ${_target_name})
        foreach (framework IN LISTS _private_frameworks)
            _WEBKIT_TARGET_LINK_FRAMEWORK_INTO(${_target_name} ${framework} _public_frameworks _private_frameworks)
        endforeach ()
    endif ()

    # Add to the ${target_name}_LIBRARIES
    if (_public_frameworks)
        list(REMOVE_DUPLICATES _public_frameworks)
    endif ()
    foreach (framework IN LISTS _public_frameworks)
        # FIXME: https://bugs.webkit.org/show_bug.cgi?id=231774
        if (APPLE)
            list(APPEND ${_target_name}_PRIVATE_LIBRARIES WebKit::${framework})
        else ()
            list(APPEND ${_target_name}_LIBRARIES WebKit::${framework})
        endif ()
    endforeach ()

    # Add to the ${target_name}_PRIVATE_LIBRARIES
    if (_private_frameworks)
        list(REMOVE_DUPLICATES _private_frameworks)
    endif ()
    foreach (framework IN LISTS _private_frameworks)
        if (${_target_name}_LIBRARY_TYPE STREQUAL "SHARED")
            get_property(_linked_libraries GLOBAL PROPERTY ${framework}_PUBLIC_LIBRARIES)
            list(APPEND ${_target_name}_INTERFACE_LIBRARIES
                ${_linked_libraries}
            )
            list(APPEND ${_target_name}_INTERFACE_INCLUDE_DIRECTORIES
                ${${framework}_FRAMEWORK_HEADERS_DIR}
                ${${framework}_PRIVATE_FRAMEWORK_HEADERS_DIR}
            )
            list(APPEND ${_target_name}_PRIVATE_LIBRARIES WebKit::${framework})
            if (${framework}_LIBRARY_TYPE STREQUAL "OBJECT")
                list(APPEND ${_target_name}_PRIVATE_LIBRARIES "$<FILTER:$<TARGET_OBJECTS:${framework}>,EXCLUDE,\\.(g|p)ch$>")
                if (TARGET ${framework}_c)
                    list(APPEND ${_target_name}_PRIVATE_LIBRARIES "$<FILTER:$<TARGET_OBJECTS:${framework}_c>,EXCLUDE,\\.(g|p)ch$>")
                endif ()
            endif ()
        else ()
            list(APPEND ${_target_name}_LIBRARIES WebKit::${framework})
        endif ()
    endforeach ()

    set_property(GLOBAL PROPERTY ${_target_name}_FRAMEWORKS ${_public_frameworks})
    set_property(GLOBAL PROPERTY ${_target_name}_PRIVATE_FRAMEWORKS ${_private_frameworks})
endmacro()

macro(_WEBKIT_TARGET_LINK_FRAMEWORK _target)
    foreach (framework IN LISTS ${_target}_FRAMEWORKS)
        get_property(_linked_into GLOBAL PROPERTY ${framework}_LINKED_INTO)

        # See if the target is linking a framework that the specified framework is already linked into
        if ((NOT _linked_into) OR (framework STREQUAL _linked_into) OR (NOT _linked_into IN_LIST ${_target}_FRAMEWORKS))
            list(APPEND ${_target}_PRIVATE_LIBRARIES WebKit::${framework})

            # The WebKit:: alias targets do not propagate OBJECT libraries so the
            # underyling library's objects are explicitly added to link properly
            if (TARGET ${framework} AND ${framework}_LIBRARY_TYPE STREQUAL "OBJECT")
                list(APPEND ${_target}_PRIVATE_LIBRARIES "$<FILTER:$<TARGET_OBJECTS:${framework}>,EXCLUDE,\\.(g|p)ch$>")
                if (TARGET ${framework}_c)
                    list(APPEND ${_target}_PRIVATE_LIBRARIES "$<FILTER:$<TARGET_OBJECTS:${framework}_c>,EXCLUDE,\\.(g|p)ch$>")
                endif ()
            endif ()
        endif ()
    endforeach ()
endmacro()

macro(_WEBKIT_LIBRARY_LINK_FRAMEWORK _target)
    # See if the library is SHARED and if so just link frameworks the same as executables
    if (${_target}_LIBRARY_TYPE STREQUAL SHARED)
        _WEBKIT_TARGET_LINK_FRAMEWORK(${_target})
    else ()
        # Include the framework headers but don't try and link the frameworks
        foreach (framework IN LISTS ${_target}_FRAMEWORKS)
            get_target_property(_is_framework ${framework} FRAMEWORK)
            if (_is_framework)
                target_compile_options(${_target} PRIVATE -F${CMAKE_BINARY_DIR})
            else ()
                list(APPEND ${_target}_INCLUDE_DIRECTORIES
                    ${${framework}_FRAMEWORK_HEADERS_DIR}
                    ${${framework}_PRIVATE_FRAMEWORK_HEADERS_DIR}
                )
            endif ()
        endforeach ()
    endif ()
endmacro()

# Frameworks have system install names, so an executable run from the build
# directory loads the system copies unless DYLD_FRAMEWORK_PATH points back at
# the build. Bake that in, relative to every directory the executable can run
# from, including any listed in ${_target}_ADDITIONAL_RUNTIME_DIRECTORIES. An
# explicit DYLD_FRAMEWORK_PATH in the environment is searched first.
function(_WEBKIT_ADD_DYLD_FRAMEWORK_PATH _target)
    if (NOT DEVELOPER_MODE)
        return ()
    endif ()
    # Executables placed outside the CMAKE_LIBRARY_OUTPUT_DIRECTORY live inside
    # WebKit's bundles, which set up their own search paths or don't have paths
    # at all. e.g. XPC services and App extensions.
    get_target_property(_runtime_dir ${_target} RUNTIME_OUTPUT_DIRECTORY)
    if (NOT _runtime_dir STREQUAL CMAKE_LIBRARY_OUTPUT_DIRECTORY)
        return ()
    endif ()

    set(_executable_dir "${_runtime_dir}")
    get_target_property(_is_app_bundle ${_target} MACOSX_BUNDLE)
    if (_is_app_bundle)
        get_target_property(_output_name ${_target} OUTPUT_NAME)
        if (NOT _output_name)
            set(_output_name ${_target})
        endif ()
        string(APPEND _executable_dir "/${_output_name}.app")
        if (WEBKIT_SDK_IS_MACOS)
            string(APPEND _executable_dir "/Contents/MacOS")
        endif ()
    endif ()

    set(_search_paths)
    foreach (_dir IN ITEMS "${_executable_dir}" ${${_target}_ADDITIONAL_RUNTIME_DIRECTORIES})
        file(RELATIVE_PATH _path "${_dir}" "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}")
        # Keep the trailing slash even when _path is empty to workaround bare @executable_path bug in dyld: rdar://189970045
        list(APPEND _search_paths "@executable_path/${_path}")
    endforeach ()
    list(JOIN _search_paths ":" _search_paths)

    target_link_options(${_target} PRIVATE
        "LINKER:-dyld_env,DYLD_FRAMEWORK_PATH=${_search_paths}"
        "LINKER:-dyld_env,DYLD_LIBRARY_PATH=${_search_paths}"
    )
endfunction()

# Produce a .dSYM bundle and strips debugging symbols for a Mach-O target after
# linking. Needs to be called before code signing.
function(_WEBKIT_ADD_DSYM _target)
    if (NOT GENERATE_DSYM OR NOT APPLE)
        return ()
    endif ()
    get_target_property(_skip_dsym ${_target} SKIP_DSYM)
    if (_skip_dsym)
        return ()
    endif ()
    # Skip targets that will be linked into other targets (i.e. static and
    # object libraries).
    get_target_property(_target_type ${_target} TYPE)
    if (NOT _target_type MATCHES "^(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)$")
        return ()
    endif ()

    # Produce the dSYM in the build directory, next to whichever binary it's
    # based on.
    get_target_property(_is_framework ${_target} FRAMEWORK)
    get_target_property(_is_loadable_bundle ${_target} BUNDLE)
    if (_target_type STREQUAL "EXECUTABLE")
        get_target_property(_is_app_bundle ${_target} MACOSX_BUNDLE)
    endif ()
    if (_is_framework OR _is_app_bundle OR _is_loadable_bundle)
        set(_dsym "${CMAKE_BINARY_DIR}/$<TARGET_BUNDLE_DIR_NAME:${_target}>.dSYM")
    else ()
        set(_dsym "${CMAKE_BINARY_DIR}/$<TARGET_FILE_NAME:${_target}>.dSYM")
    endif ()

    add_custom_command(
        TARGET ${_target} POST_BUILD
        # Ninja doesn't track the dSYM bundle, and it can accumulate stale
        # metadata, so always remove it before rebuilding.
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${_dsym}
        COMMAND ${DSYMUTIL_EXECUTABLE} --out ${_dsym} $<TARGET_FILE:${_target}>
        # Remove debugging symbol table from the main binary.
        COMMAND ${CMAKE_STRIP} -S $<TARGET_FILE:${_target}>
        VERBATIM
        COMMENT "Generating dSYM for ${_target}")
endfunction()

function(_WEBKIT_ADD_CODE_SIGN _target)
    get_target_property(_skip_codesign ${_target} SKIP_CODESIGN)
    if (_skip_codesign)
        return ()
    endif ()
    get_target_property(_identity ${_target} CODE_SIGN_IDENTITY)
    if (NOT _identity)
        set(_identity ${WEBKIT_CODE_SIGN_IDENTITY})
    endif ()
    if (NOT _identity)
        set(_identity "-")
    endif ()
    cmake_parse_arguments(_arg "" "" "DEPENDS" ${ARGN})
    # Targets that build a bundle need to sign the entire bundle. For
    # frameworks, this is automatic, but auxiliary bundles like XPC services
    # may set an explicit bundle path with the CODE_SIGN_BUNDLE property.
    get_target_property(_is_framework ${_target} FRAMEWORK)
    get_target_property(_sign_bundle ${_target} CODE_SIGN_BUNDLE)
    if (_sign_bundle)
        set(_sign_path "${_sign_bundle}")
    elseif (_is_framework)
        set(_sign_path "$<TARGET_BUNDLE_DIR:${_target}>")
    else ()
        set(_sign_path "$<TARGET_FILE:${_target}>")
    endif ()
    set(_cstemp_path "$<TARGET_FILE:${_target}>.cstemp")
    get_target_property(_extra_flags ${_target} CODE_SIGN_FLAGS)
    if (NOT _extra_flags)
        set(_extra_flags "")
    endif ()
    get_target_property(_entitlements_path ${_target} CODE_SIGN_ENTITLEMENTS)
    if (NOT _entitlements_path AND NOT _is_framework AND DEVELOPER_MODE)
        set(_entitlements_path "${CMAKE_BINARY_DIR}/get-task-allow.entitlements")
        WEBKIT_WRITE_DEFAULT_DEVELOPMENT_ENTITLEMENTS(${_entitlements_path})
    endif ()
    set(_entitlements "")
    if (_entitlements_path)
        set(_entitlements --entitlements ${_entitlements_path})
        list(APPEND _arg_DEPENDS ${_entitlements_path})
    endif ()

    # Inputs registered with WEBKIT_ADD_CODE_SIGN_INPUTS() and the copy helpers, whenever that happens.
    set(_input_keys ${_target})
    get_target_property(_output_name ${_target} OUTPUT_NAME)
    if (NOT _output_name)
        set(_output_name ${_target})
    endif ()
    get_target_property(_target_type ${_target} TYPE)
    get_target_property(_is_app ${_target} MACOSX_BUNDLE)
    get_target_property(_is_loadable_bundle ${_target} BUNDLE)
    if (_is_framework)
        list(APPEND _input_keys ${_output_name}.framework)
    elseif (_sign_bundle AND NOT _sign_bundle MATCHES "\\$<")
        get_filename_component(_bundle_name "${_sign_bundle}" NAME)
        list(APPEND _input_keys ${_bundle_name})
    elseif (_is_app AND _target_type STREQUAL "EXECUTABLE")
        list(APPEND _input_keys ${_output_name}.app)
    elseif (_is_loadable_bundle AND _target_type STREQUAL "MODULE_LIBRARY")
        get_target_property(_bundle_extension ${_target} BUNDLE_EXTENSION)
        if (NOT _bundle_extension)
            set(_bundle_extension bundle)
        endif ()
        list(APPEND _input_keys ${_output_name}.${_bundle_extension})
    endif ()
    foreach (_key IN LISTS _input_keys)
        _WEBKIT_CODE_SIGN_INPUTS_PROPERTY(_property ${_key})
        list(APPEND _arg_DEPENDS "$<TARGET_GENEX_EVAL:WebKitCodeSignInputs,$<TARGET_PROPERTY:WebKitCodeSignInputs,${_property}>>")
    endforeach ()
    set_property(GLOBAL APPEND PROPERTY _WEBKIT_CODE_SIGNED_TARGETS ${_target})

    # Info.plist changes break the signature.
    get_target_property(_info_plist ${_target} MACOSX_FRAMEWORK_INFO_PLIST)
    if (_info_plist)
        if (WEBKIT_SDK_IS_MACOS)
            list(APPEND _arg_DEPENDS
                "$<TARGET_BUNDLE_CONTENT_DIR:${_target}>/Resources/Info.plist")
        else ()
            list(APPEND _arg_DEPENDS
                "$<TARGET_BUNDLE_CONTENT_DIR:${_target}>/Info.plist")
        endif ()
    endif ()

    if (NOT _is_framework)
        # Executables and dylibs have no "sign last" ordering constraint (unlike a
        # framework, which must sign after its embedded bundles). Attach the
        # signing as a POST_BUILD step so that building the target directly,
        # e.g. `cmake --build . --target jsc`, always signs it. A stamp-based
        # target that only runs during an `all` build would leave a directly
        # built executable unsigned and unable to JIT (webkit.org/b/320034).
        add_custom_command(
            TARGET ${_target} POST_BUILD
            # Work around rdar://145010536 when a previous codesign task was interrupted.
            COMMAND rm -f ${_cstemp_path}
            COMMAND set -o pipefail &&
                ${WEBKITADDITIONS_CODESIGN_PRELUDE}
                /usr/bin/codesign --force --sign ${_identity} ${_extra_flags} ${_entitlements} ${_sign_path} 2>&1 |
                sed "/replacing existing signature/d"
            VERBATIM
            COMMENT "Code signing ${_target}")
        # A POST_BUILD command only re-runs when the target relinks, so make a
        # change to any signing input, like the entitlements or the inputs
        # registered with WEBKIT_ADD_CODE_SIGN_INPUTS(), force a relink; otherwise
        # the binary would stay signed with the stale inputs.
        if (_arg_DEPENDS)
            set_property(TARGET ${_target} APPEND PROPERTY
                LINK_DEPENDS ${_arg_DEPENDS})
        endif ()
        # Preserve a named ${_target}_CodeSign target so ordering edges elsewhere
        # (e.g. WebKit.framework signing after its XPC services) keep resolving.
        # The POST_BUILD command above performs the actual signing when the
        # target builds, so this target only needs to depend on it.
        add_custom_target(${_target}_CodeSign ALL)
        add_dependencies(${_target}_CodeSign ${_target})
        return ()
    endif ()

    set(_codesign_stamp "${CMAKE_CURRENT_BINARY_DIR}/${_target}-codesign.stamp")

    add_custom_command(
        OUTPUT ${_codesign_stamp}
        DEPENDS $<TARGET_FILE:${_target}> ${_arg_DEPENDS}
        # Work around rdar://145010536 when a previous codesign task was interrupted.
        COMMAND rm -f ${_cstemp_path}
        COMMAND set -o pipefail &&
            ${WEBKITADDITIONS_CODESIGN_PRELUDE}
            /usr/bin/codesign --force --sign ${_identity} ${_extra_flags} ${_entitlements} ${_sign_path} 2>&1 |
            sed "/replacing existing signature/d"
        COMMAND ${CMAKE_COMMAND} -E touch ${_codesign_stamp}
        VERBATIM
        COMMENT "Code signing ${_target}")

    # Consumers link-depend on this stamp so a re-sign alone does not relink them.
    set(_uuid_file "${CMAKE_CURRENT_BINARY_DIR}/${_target}-uuid.txt")
    set(_link_stamp "${CMAKE_CURRENT_BINARY_DIR}/${_target}-link.stamp")
    add_custom_command(
        TARGET ${_target} POST_BUILD
        BYPRODUCTS ${_uuid_file}
        COMMAND ${DWARFDUMP_EXECUTABLE} --uuid $<TARGET_FILE:${_target}> > ${_uuid_file}
        VERBATIM)
    add_custom_command(
        OUTPUT ${_link_stamp}
        DEPENDS ${_codesign_stamp} ${_uuid_file}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_uuid_file} ${_link_stamp}
        VERBATIM)
    add_custom_target(${_target}_CodeSign ALL DEPENDS ${_codesign_stamp} ${_link_stamp})
    add_dependencies(${_target}_CodeSign ${_target})

    # Helpers copied into the framework link before it is signed, since its signature covers them.
    set(_consumer_link_stamp ${_link_stamp})
    if (${_target}_HELPERS)
        foreach (_helper IN LISTS ${_target}_HELPERS)
            set_property(GLOBAL PROPERTY _WEBKIT_FRAMEWORK_HELPERS_DIR_${_helper}
                "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/${_output_name}.framework/${WEBKIT_FRAMEWORK_VERSION_PATH}Helpers")
        endforeach ()
        set(_consumer_link_stamp "$<IF:$<IN_LIST:$<TARGET_PROPERTY:NAME>,${${_target}_HELPERS}>,${_uuid_file},${_link_stamp}>")
    endif ()
    set_target_properties(${_target} PROPERTIES LINK_STAMP "${_consumer_link_stamp}" UUID_FILE ${_uuid_file})
endfunction()

# Signing inputs live in WebKitCodeSignInputs properties keyed by target or bundle name, read at generate time.
function(_WEBKIT_CODE_SIGN_INPUTS_PROPERTY _out_var _key)
    if (NOT TARGET WebKitCodeSignInputs)
        add_library(WebKitCodeSignInputs INTERFACE)
    endif ()
    string(MAKE_C_IDENTIFIER "${_key}" _id)
    set(${_out_var} WEBKIT_CODE_SIGN_INPUTS_${_id} PARENT_SCOPE)
endfunction()

# Sets _out_var to the name of the innermost bundle containing _dir, or to an empty string.
function(_WEBKIT_INNERMOST_BUNDLE _out_var _dir)
    string(REGEX MATCHALL "[^/]+\\.(framework|xpc|appex|app|bundle)/" _bundles "${_dir}/")
    set(_bundle "")
    if (_bundles)
        list(GET _bundles -1 _bundle)
        string(REGEX REPLACE "/$" "" _bundle "${_bundle}")
    endif ()
    set(${_out_var} "${_bundle}" PARENT_SCOPE)
endfunction()

# Makes the files written into _dir signing inputs of the innermost bundle containing _dir, if any.
function(_WEBKIT_ADD_BUNDLE_CODE_SIGN_INPUTS _dir)
    _WEBKIT_INNERMOST_BUNDLE(_bundle "${_dir}")
    if (NOT APPLE OR NOT _bundle OR NOT ARGN)
        return ()
    endif ()
    _WEBKIT_CODE_SIGN_INPUTS_PROPERTY(_property ${_bundle})
    set_property(TARGET WebKitCodeSignInputs APPEND PROPERTY ${_property} ${ARGN})
    set_property(GLOBAL APPEND PROPERTY _WEBKIT_BUNDLE_DIRECTORIES_${_property} "${_dir}")
endfunction()

# Adds signing inputs that no copy helper writes, from any directory and before or after the target is signed.
function(WEBKIT_ADD_CODE_SIGN_INPUTS _target)
    if (NOT APPLE)
        return ()
    endif ()
    _WEBKIT_CODE_SIGN_INPUTS_PROPERTY(_property ${_target})
    set_property(TARGET WebKitCodeSignInputs APPEND PROPERTY ${_property} ${ARGN})
    get_property(_deferred GLOBAL PROPERTY _WEBKIT_CODE_SIGN_INPUT_TARGETS SET)
    if (NOT _deferred)
        cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _WEBKIT_CHECK_CODE_SIGN_INPUT_TARGETS)
    endif ()
    set_property(GLOBAL APPEND PROPERTY _WEBKIT_CODE_SIGN_INPUT_TARGETS ${_target})
endfunction()

# Stops configuring if WEBKIT_ADD_CODE_SIGN_INPUTS() named a target that is never signed, which would drop its inputs.
function(_WEBKIT_CHECK_CODE_SIGN_INPUT_TARGETS)
    get_property(_targets GLOBAL PROPERTY _WEBKIT_CODE_SIGN_INPUT_TARGETS)
    get_property(_signed_targets GLOBAL PROPERTY _WEBKIT_CODE_SIGNED_TARGETS)
    list(REMOVE_DUPLICATES _targets)
    foreach (_target IN LISTS _targets)
        if (_target IN_LIST _signed_targets)
            continue ()
        endif ()
        if (TARGET ${_target})
            get_target_property(_skip_codesign ${_target} SKIP_CODESIGN)
            get_target_property(_type ${_target} TYPE)
            if (_skip_codesign OR NOT _type MATCHES "^(SHARED_LIBRARY|MODULE_LIBRARY|EXECUTABLE)$")
                continue ()
            endif ()
        endif ()
        message(FATAL_ERROR "WEBKIT_ADD_CODE_SIGN_INPUTS(${_target}): ${_target} is not signed by WEBKIT_FRAMEWORK(), WEBKIT_LIBRARY() or WEBKIT_EXECUTABLE()")
    endforeach ()
endfunction()

macro(_WEBKIT_TARGET_INTERFACE _target)
    add_library(${_target}_PostBuild INTERFACE)
    target_link_libraries(${_target}_PostBuild INTERFACE ${${_target}_INTERFACE_LIBRARIES})
    target_include_directories(${_target}_PostBuild INTERFACE ${${_target}_INTERFACE_INCLUDE_DIRECTORIES})
    if (${_target}_INTERFACE_DEPENDENCIES)
        add_dependencies(${_target}_PostBuild ${${_target}_INTERFACE_DEPENDENCIES})
    endif ()
    if (${_target}_INTERFACE_LINK_DEPENDS)
        set_property(TARGET ${_target}_PostBuild PROPERTY
            INTERFACE_LINK_DEPENDS ${${_target}_INTERFACE_LINK_DEPENDS})
    endif ()
    if (NOT ${_target}_LIBRARY_TYPE STREQUAL "SHARED")
        target_compile_definitions(${_target}_PostBuild INTERFACE "STATICALLY_LINKED_WITH_${_target}")
    endif ()
    if (TARGET ${_target}_CodeSign)
        get_target_property(_link_stamp ${_target} LINK_STAMP)
        if (_link_stamp)
            # add_dependencies() on a utility target would order every consumer's
            # objects behind signing; only linking reads the signed binary.
            set_property(TARGET ${_target}_PostBuild APPEND PROPERTY
                INTERFACE_LINK_DEPENDS "${_link_stamp}")
        else ()
            # Executables sign in POST_BUILD and have no stamp.
            add_dependencies(${_target}_PostBuild ${_target}_CodeSign)
        endif ()
    endif ()
    add_library(WebKit::${_target} ALIAS ${_target}_PostBuild)
endmacro()

macro(WEBKIT_FRAMEWORK _target)
    _WEBKIT_FRAMEWORK_LINK_FRAMEWORK(${_target})
    _WEBKIT_TARGET(${_target})
    _WEBKIT_TARGET_ANALYZE(${_target})

    # Apply PGO compile flags only to library targets (not executables) to avoid duplicate symbol errors
    # Link flags are applied globally via CMAKE_SHARED_LINKER_FLAGS for LTO compatibility
    if (PGO_COMPILE_OPTIONS)
        target_compile_options(${_target} PRIVATE ${PGO_COMPILE_OPTIONS})
    endif ()

    if (${_target}_OUTPUT_NAME)
        set_target_properties(${_target} PROPERTIES OUTPUT_NAME ${${_target}_OUTPUT_NAME})
    endif ()

    if (${_target}_PRE_BUILD_COMMAND)
        add_custom_target(_${_target}_PreBuild COMMAND ${${_target}_PRE_BUILD_COMMAND} VERBATIM)
        add_dependencies(${_target} _${_target}_PreBuild)
    endif ()

    if (${_target}_POST_BUILD_COMMAND)
        add_custom_command(TARGET ${_target} POST_BUILD COMMAND ${${_target}_POST_BUILD_COMMAND} VERBATIM)
    endif ()

    if (APPLE AND NOT PORT STREQUAL "GTK" AND ${${_target}_LIBRARY_TYPE} MATCHES SHARED)
        set_target_properties(${_target} PROPERTIES FRAMEWORK TRUE)
        target_compile_options(${_target} BEFORE PUBLIC -F${CMAKE_BINARY_DIR})
        install(TARGETS ${_target} FRAMEWORK DESTINATION ${LIB_INSTALL_DIR})
        _WEBKIT_CREATE_FRAMEWORK_BUNDLE_STRUCTURE(${_target})
        _WEBKIT_ADD_DSYM(${_target})
        _WEBKIT_ADD_CODE_SIGN(${_target} DEPENDS ${${_target}_CODE_SIGN_INPUTS})
    endif ()

    _WEBKIT_TARGET_INTERFACE(${_target})
endmacro()

macro(WEBKIT_LIBRARY _target)
    _WEBKIT_LIBRARY_LINK_FRAMEWORK(${_target})
    _WEBKIT_TARGET(${_target})
    _WEBKIT_TARGET_ANALYZE(${_target})

    # Apply PGO compile flags only to library targets (not executables) to avoid duplicate symbol errors
    # Link flags are applied globally via CMAKE_SHARED_LINKER_FLAGS for LTO compatibility
    if (PGO_COMPILE_OPTIONS)
        target_compile_options(${_target} PRIVATE ${PGO_COMPILE_OPTIONS})
    endif ()

    if (${_target}_OUTPUT_NAME)
        set_target_properties(${_target} PROPERTIES OUTPUT_NAME ${${_target}_OUTPUT_NAME})
    endif ()

    if (APPLE AND ${${_target}_LIBRARY_TYPE} MATCHES "SHARED|MODULE")
        _WEBKIT_ADD_DSYM(${_target})
        _WEBKIT_ADD_CODE_SIGN(${_target} DEPENDS ${${_target}_CODE_SIGN_INPUTS})
    endif ()

    _WEBKIT_TARGET_INTERFACE(${_target})
endmacro()

macro(WEBKIT_EXECUTABLE _target)
    _WEBKIT_TARGET_LINK_FRAMEWORK(${_target})
    _WEBKIT_TARGET(${_target})
    _WEBKIT_TARGET_ANALYZE(${_target})

    if (${_target}_OUTPUT_NAME)
        set_target_properties(${_target} PROPERTIES OUTPUT_NAME ${${_target}_OUTPUT_NAME})
    endif ()

    if (APPLE)
        _WEBKIT_ADD_DYLD_FRAMEWORK_PATH(${_target})
        _WEBKIT_ADD_DSYM(${_target})
        _WEBKIT_ADD_CODE_SIGN(${_target} DEPENDS ${${_target}_CODE_SIGN_INPUTS})
        get_property(_helpers_dir GLOBAL PROPERTY _WEBKIT_FRAMEWORK_HELPERS_DIR_${_target})
        if (_helpers_dir)
            add_custom_command(TARGET ${_target} POST_BUILD
                BYPRODUCTS "${_helpers_dir}/${_target}"
                COMMAND ${CMAKE_COMMAND} -E rm -f "${_helpers_dir}/${_target}"
                COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${_target}> "${_helpers_dir}/${_target}"
                VERBATIM)
            _WEBKIT_ADD_BUNDLE_CODE_SIGN_INPUTS("${_helpers_dir}" "${_helpers_dir}/${_target}")
        endif ()
        unset(_helpers_dir)
    endif ()
endmacro()

function(_WEBKIT_CREATE_FRAMEWORK_BUNDLE_STRUCTURE _target)
    if (WEBKIT_SDK_IS_MACOS)
        file(MAKE_DIRECTORY
            "${CMAKE_BINARY_DIR}/${_target}.framework/Versions/A")
        file(CREATE_LINK "A"
            "${CMAKE_BINARY_DIR}/${_target}.framework/Versions/Current" SYMBOLIC)
    endif ()

    get_property(_deferred GLOBAL PROPERTY _WEBKIT_FRAMEWORK_BUNDLES SET)
    if (NOT _deferred)
        cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _WEBKIT_CREATE_FRAMEWORK_HEADER_DIRECTORIES)
    endif ()
    set_property(GLOBAL APPEND PROPERTY _WEBKIT_FRAMEWORK_BUNDLES ${_target})
endfunction()

# Like Xcode, gives each framework only the Headers, Modules and PrivateHeaders folders that something is installed into.
function(_WEBKIT_CREATE_FRAMEWORK_HEADER_DIRECTORIES)
    if (WEBKIT_SDK_IS_MACOS)
        set(_version "Versions/A/")
    endif ()
    get_property(_targets GLOBAL PROPERTY _WEBKIT_FRAMEWORK_BUNDLES)
    foreach (_target IN LISTS _targets)
        set(_bundle "${CMAKE_BINARY_DIR}/${_target}.framework")
        set(_paths "")
        foreach (_key ${_target} ${_target}.framework)
            _WEBKIT_CODE_SIGN_INPUTS_PROPERTY(_property ${_key})
            get_target_property(_inputs WebKitCodeSignInputs ${_property})
            get_property(_dirs GLOBAL PROPERTY _WEBKIT_BUNDLE_DIRECTORIES_${_property})
            list(APPEND _paths ${_inputs} ${_dirs})
        endforeach ()
        foreach (_name Headers Modules PrivateHeaders)
            set(_dir "${_bundle}/${_version}${_name}")
            set(_used ${_paths})
            list(FILTER _used INCLUDE REGEX "/${_target}\\.framework/(Versions/A/)?${_name}(/|$)")
            if (NOT _used)
                if (IS_DIRECTORY "${_dir}" AND NOT IS_SYMLINK "${_dir}")
                    file(GLOB _contents LIST_DIRECTORIES true "${_dir}/*" "${_dir}/.*") # NOLINT(command/glob)
                    if (NOT _contents)
                        file(REMOVE_RECURSE "${_dir}")
                        file(REMOVE "${_bundle}/${_name}")
                    endif ()
                endif ()
                continue ()
            endif ()
            file(MAKE_DIRECTORY "${_dir}")
            if (WEBKIT_SDK_IS_MACOS)
                file(CREATE_LINK "Versions/Current/${_name}" "${_bundle}/${_name}" SYMBOLIC)
            endif ()
        endforeach ()
    endforeach ()
endfunction()

# Gives a macOS framework that embeds other frameworks its Versions/A/Frameworks folder and top-level Frameworks link.
function(WEBKIT_CREATE_FRAMEWORKS_DIRECTORY _target)
    if (WEBKIT_SDK_IS_MACOS)
        file(MAKE_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/${_target}.framework/Versions/A/Frameworks")
        file(CREATE_LINK Versions/Current/Frameworks "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/${_target}.framework/Frameworks" SYMBOLIC)
    endif ()
endfunction()

# Symlinks each source to its destination with one ln -sf step per destination directory and batch.
function(_WEBKIT_ADD_SYMLINK_COMMANDS _dst_files_var _srcs _dsts)
    set(_dirs "")
    foreach (_src _dst IN ZIP_LISTS _srcs _dsts)
        get_property(_has_rule GLOBAL PROPERTY "_WEBKIT_SYMLINK:${_dst}" SET)
        get_source_file_property(_generated "${_dst}" GENERATED)
        if (_has_rule OR _generated)
            continue ()
        endif ()
        set_property(GLOBAL PROPERTY "_WEBKIT_SYMLINK:${_dst}" 1)
        get_filename_component(_dir "${_dst}" DIRECTORY)
        list(FIND _dirs "${_dir}" _i)
        if (_i EQUAL -1)
            list(LENGTH _dirs _i)
            list(APPEND _dirs "${_dir}")
        endif ()
        list(APPEND _srcs_${_i} "${_src}")
    endforeach ()
    foreach (_dir IN LISTS _dirs)
        list(FIND _dirs "${_dir}" _i)
        list(LENGTH _srcs_${_i} _n)
        math(EXPR _last "${_n} - 1")
        foreach (_start RANGE 0 ${_last} 256)
            list(SUBLIST _srcs_${_i} ${_start} 256 _batch)
            list(TRANSFORM _batch REPLACE "^.*/" "${_dir}/" OUTPUT_VARIABLE _outputs)
            add_custom_command(OUTPUT ${_outputs}
                COMMAND ln -sf ${_batch} ${_dir}
                DEPENDS ${_batch}
                COMMENT "Symlinking headers into ${_dir}"
                VERBATIM
            )
        endforeach ()
    endforeach ()
    set(${_dst_files_var} ${${_dst_files_var}} ${_dsts} PARENT_SCOPE)
endfunction()

# Deletes what <target_name> installed the last time CMake ran but no longer installs. Nothing else
# removes a copy or symlink whose source was dropped from a file list, and module maps that name a
# destination directory as an `umbrella` keep compiling it. Changing a file list edits a CMake file,
# which reruns CMake, so this is where to notice. What was installed is recorded next to the target.
function(_WEBKIT_REMOVE_STALE_INSTALLED_FILES target_name)
    set(installed ${ARGN})
    list(REMOVE_DUPLICATES installed)
    set(manifest "${CMAKE_CURRENT_BINARY_DIR}/${target_name}.copied-files")
    if (EXISTS "${manifest}")
        file(STRINGS "${manifest}" stale ENCODING UTF-8)
        if (installed)
            list(REMOVE_ITEM stale ${installed})
        endif ()
        foreach (file IN LISTS stale)
            message(STATUS "Removing ${file}, which ${target_name} no longer installs")
            file(REMOVE "${file}")
        endforeach ()
    endif ()
    list(JOIN installed "\n" contents)
    file(WRITE "${manifest}" "${contents}\n")
endfunction()

# STAMP makes each copy's ninja output a stamp file rather than the copy, so `ninja -t cleandead` in a
# revision that writes those destinations outside ninja leaves them alone. It requires NO_SYMLINK.
function(WEBKIT_COPY_FILES target_name)
    set(options FLATTENED NO_SYMLINK STAMP)
    set(oneValueArgs DESTINATION)
    set(multiValueArgs FILES COMMAND)
    cmake_parse_arguments(opt "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
    if (opt_STAMP AND APPLE AND NOT opt_NO_SYMLINK AND NOT opt_COMMAND)
        message(FATAL_ERROR "WEBKIT_COPY_FILES(${target_name}): STAMP requires NO_SYMLINK")
    endif ()
    set(files ${opt_FILES})
    set(dst_files)
    set(outputs)

    foreach (file IN LISTS files)
        set(remove_stamp FALSE)
        if (IS_ABSOLUTE ${file})
            set(src_file ${file})
        else ()
            set(src_file ${CMAKE_CURRENT_SOURCE_DIR}/${file})
        endif ()
        if (opt_FLATTENED)
            get_filename_component(filename ${file} NAME)
            set(dst_file ${opt_DESTINATION}/${filename})
        else ()
            get_filename_component(file_dir ${file} DIRECTORY)
            file(MAKE_DIRECTORY ${opt_DESTINATION}/${file_dir})
            set(dst_file ${opt_DESTINATION}/${file})
        endif ()
        # On macOS, symlink instead of copy so #import deduplicates headers reachable
        # via both forwarded (<WebKit/X.h>) and source-tree paths.
        # NO_SYMLINK for destinations post-processed in-place (e.g. ANGLE headers).
        if (opt_COMMAND)
            set(command ${opt_COMMAND})
        elseif (APPLE AND NOT opt_NO_SYMLINK)
            if (CMAKE_GENERATOR MATCHES "Ninja")
                list(APPEND link_srcs ${src_file})
                list(APPEND link_dsts ${dst_file})
                continue ()
            endif ()
            set(command ln -sfn)
        else ()
            set(command ${CMAKE_COMMAND} -E copy_if_different)
            # Delete a symlink here because copy_if_different leaves one in place when its target matches.
            if (IS_SYMLINK "${dst_file}")
                file(REMOVE "${dst_file}")
                set(remove_stamp TRUE)
            endif ()
        endif ()
        if (opt_STAMP)
            file(RELATIVE_PATH stamp_name "${opt_DESTINATION}" "${dst_file}")
            set(output "${CMAKE_CURRENT_BINARY_DIR}/${target_name}-stamps/${stamp_name}.stamp")
            if (remove_stamp)
                file(REMOVE "${output}")
            endif ()
            add_custom_command(OUTPUT ${output}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${opt_DESTINATION}
                COMMAND ${command} ${src_file} ${dst_file}
                COMMAND ${CMAKE_COMMAND} -E touch ${output}
                MAIN_DEPENDENCY ${src_file}
                VERBATIM
            )
        else ()
            set(output ${dst_file})
            add_custom_command(OUTPUT ${dst_file}
                COMMAND ${command} ${src_file} ${dst_file}
                MAIN_DEPENDENCY ${src_file}
                VERBATIM
            )
        endif ()
        list(APPEND dst_files ${dst_file})
        list(APPEND outputs ${output})
    endforeach ()
    set(symlink_dsts)
    _WEBKIT_ADD_SYMLINK_COMMANDS(symlink_dsts "${link_srcs}" "${link_dsts}")
    list(APPEND dst_files ${symlink_dsts})
    list(APPEND outputs ${symlink_dsts})
    _WEBKIT_REMOVE_STALE_INSTALLED_FILES(${target_name} ${dst_files})
    add_custom_target(${target_name} ALL DEPENDS ${outputs})
    _WEBKIT_ADD_BUNDLE_CODE_SIGN_INPUTS("${opt_DESTINATION}" ${outputs})
endfunction()

function(WEBKIT_SYMLINK_FILES target_name)
    if (APPLE)
        WEBKIT_COPY_FILES(${target_name} ${ARGN})
        return ()
    endif ()
    set(options FLATTENED)
    set(oneValueArgs DESTINATION)
    set(multiValueArgs FILES)
    cmake_parse_arguments(opt "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
    set(files ${opt_FILES})
    set(dst_files)
    file(MAKE_DIRECTORY ${opt_DESTINATION})

    foreach (file IN LISTS files)
        if (IS_ABSOLUTE ${file})
            set(src_file ${file})
        else ()
            set(src_file ${CMAKE_CURRENT_SOURCE_DIR}/${file})
        endif ()
        if (opt_FLATTENED)
            get_filename_component(filename ${file} NAME)
            set(dst_file ${opt_DESTINATION}/${filename})
        else ()
            get_filename_component(file_dir ${file} DIRECTORY)
            file(MAKE_DIRECTORY ${opt_DESTINATION}/${file_dir})
            set(dst_file ${opt_DESTINATION}/${file})
        endif ()
        if (CMAKE_HOST_UNIX)
            set(command ln -sfn)
        else ()
            set(command ${CMAKE_COMMAND} -E create_symlink)
        endif ()
        add_custom_command(OUTPUT ${dst_file}
            COMMAND ${command} ${src_file} ${dst_file}
            MAIN_DEPENDENCY ${src_file}
            VERBATIM
        )
        list(APPEND dst_files ${dst_file})
    endforeach ()
    _WEBKIT_REMOVE_STALE_INSTALLED_FILES(${target_name} ${dst_files})
    add_custom_target(${target_name} ALL DEPENDS ${dst_files})
endfunction()

# Copies the PUBLIC and PRIVATE module maps into _modules_dir as module.modulemap and module.private.modulemap.
# STAMP works as it does for WEBKIT_COPY_FILES().
function(WEBKIT_COPY_MODULE_MAPS _target _modules_dir)
    cmake_parse_arguments(opt "STAMP" "PUBLIC;PRIVATE" "" ${ARGN})
    set(_copies "${_modules_dir}/module.modulemap")
    set(_sources "${opt_PUBLIC}")
    if (opt_PRIVATE)
        list(APPEND _copies "${_modules_dir}/module.private.modulemap")
        list(APPEND _sources "${opt_PRIVATE}")
    endif ()
    set(_outputs)
    foreach (_source _copy IN ZIP_LISTS _sources _copies)
        if (opt_STAMP)
            get_filename_component(_name "${_copy}" NAME)
            set(_output "${CMAKE_CURRENT_BINARY_DIR}/${_target}-stamps/${_name}.stamp")
            add_custom_command(OUTPUT "${_output}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${_modules_dir}"
                COMMAND ${CMAKE_COMMAND} -E copy "${_source}" "${_copy}"
                COMMAND ${CMAKE_COMMAND} -E touch "${_output}"
                MAIN_DEPENDENCY "${_source}"
                VERBATIM)
        else ()
            set(_output "${_copy}")
            add_custom_command(OUTPUT "${_output}"
                COMMAND ${CMAKE_COMMAND} -E copy "${_source}" "${_output}"
                MAIN_DEPENDENCY "${_source}"
                VERBATIM)
        endif ()
        list(APPEND _outputs "${_output}")
    endforeach ()
    add_custom_target(${_target} ALL DEPENDS ${_outputs})
    _WEBKIT_ADD_BUNDLE_CODE_SIGN_INPUTS("${_modules_dir}" ${_outputs})
endfunction()

# WEBKIT_ADD_UMBRELLA_INVALIDATION_HEADER(<copy-target> DESTINATION <dir> FILES <headers>...)
#
# Works around rdar://173516139: when a header is removed from a directory that a module map names
# with `umbrella`, the Swift driver keeps reusing the explicitly built Clang module, and the first
# lookup that reaches the removed header fails with "malformed or corrupted precompiled file". The
# module maps expect a WorkAround173516139.h in the umbrella directory that changes whenever the
# header list does. Xcode re-copies it from a build rule; this writes one into DESTINATION holding a
# digest of the names of FILES. Header lists live in CMake files, so changing one re-runs CMake,
# which rewrites the digest and invalidates the module. <copy-target> installs FILES into DESTINATION.
function(WEBKIT_ADD_UMBRELLA_INVALIDATION_HEADER copy_target)
    set(oneValueArgs DESTINATION)
    set(multiValueArgs FILES)
    cmake_parse_arguments(opt "" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    set(names ${opt_FILES})
    list(TRANSFORM names REPLACE "^.*/" "")
    list(REMOVE_DUPLICATES names)
    list(SORT names)
    string(SHA256 digest "${names}")

    # file(CONFIGURE) leaves the file alone when its content is unchanged, so reconfiguring
    # without a header list change doesn't rebuild the module.
    set(staged_header "${CMAKE_CURRENT_BINARY_DIR}/${copy_target}-WorkAround173516139.h")
    file(CONFIGURE OUTPUT "${staged_header}" @ONLY CONTENT
"// Generated by CMake. Do not edit.
//
// Works around rdar://173516139. This header changes whenever the set of headers in this directory
// does, which makes the Clang module whose umbrella is this directory rebuild.
// Header list digest: ${digest}

#pragma once
")

    set(header "${opt_DESTINATION}/WorkAround173516139.h")
    add_custom_command(OUTPUT "${header}"
        # Remove first instead of copying over: earlier builds symlinked this header into the source tree.
        COMMAND ${CMAKE_COMMAND} -E rm -f "${header}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${opt_DESTINATION}"
        COMMAND ${CMAKE_COMMAND} -E copy "${staged_header}" "${header}"
        DEPENDS "${staged_header}"
        VERBATIM
    )
    add_custom_target(${copy_target}_WorkAround173516139 DEPENDS "${header}")
    add_dependencies(${copy_target} ${copy_target}_WorkAround173516139)
    _WEBKIT_ADD_BUNDLE_CODE_SIGN_INPUTS("${opt_DESTINATION}" "${header}")
endfunction()

# Copies the contents of SOURCE into DESTINATION, merging with what's already
# there. A depfile listing every file and directory in SOURCE re-runs the copy
# when anything in the tree is edited, added or removed, without globbing at
# configure time. EXCLUDE patterns skip matching SOURCE-relative paths;
# DELETE_DESTINATION removes DESTINATION first.
function(WEBKIT_COPY_DIRECTORY target_name)
    set(options DELETE_DESTINATION)
    set(oneValueArgs SOURCE DESTINATION)
    set(multiValueArgs EXCLUDE)
    cmake_parse_arguments(opt "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
    if (opt_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "WEBKIT_COPY_DIRECTORY(${target_name}): unknown arguments: ${opt_UNPARSED_ARGUMENTS}")
    endif ()

    set(script "${CMAKE_SOURCE_DIR}/Source/cmake/copy-tree-with-depfile.py")
    set(stamp "${CMAKE_CURRENT_BINARY_DIR}/${target_name}.stamp")
    set(args --source "${opt_SOURCE}" --dest "${opt_DESTINATION}" --stamp "${stamp}" --depfile "${stamp}.d")
    foreach (pattern IN LISTS opt_EXCLUDE)
        list(APPEND args --exclude "${pattern}")
    endforeach ()
    if (opt_DELETE_DESTINATION)
        list(APPEND args --delete-destination)
    endif ()

    add_custom_command(OUTPUT "${stamp}"
        COMMAND ${Python_EXECUTABLE} "${script}" ${args}
        DEPFILE "${stamp}.d"
        DEPENDS "${script}"
        COMMENT "Copying ${opt_SOURCE}"
        VERBATIM
    )
    add_custom_target(${target_name} ALL DEPENDS "${stamp}")
    set_property(TARGET ${target_name} APPEND PROPERTY ADDITIONAL_CLEAN_FILES "${opt_DESTINATION}")
    _WEBKIT_ADD_BUNDLE_CODE_SIGN_INPUTS("${opt_DESTINATION}" "${stamp}")
endfunction()

# Sets out_var to a COMMAND that writes DEPFILE, listing every file and
# directory under DIRECTORIES as dependencies of OUTPUT. Append it to an
# add_custom_command whose tool reads those directories itself, and pass the
# same DEPFILE there. The tool's command line must not depend on what's in the
# directories, since only the depfile sees them change.
function(webkit_get_directory_depfile_command out_var)
    set(oneValueArgs OUTPUT DEPFILE)
    set(multiValueArgs DIRECTORIES)
    cmake_parse_arguments(opt "" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
    if (opt_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "webkit_get_directory_depfile_command: unknown arguments: ${opt_UNPARSED_ARGUMENTS}")
    endif ()

    set(command ${Python_EXECUTABLE} "${CMAKE_SOURCE_DIR}/Source/cmake/copy-tree-with-depfile.py")
    foreach (directory IN LISTS opt_DIRECTORIES)
        list(APPEND command --source "${directory}")
    endforeach ()
    list(APPEND command --depfile "${opt_DEPFILE}" --depfile-target "${opt_OUTPUT}")
    set(${out_var} ${command} PARENT_SCOPE)
endfunction()

# Helper macros for debugging CMake problems.
macro(WEBKIT_DEBUG_DUMP_COMMANDS)
    set(CMAKE_VERBOSE_MAKEFILE ON)
endmacro()

macro(WEBKIT_DEBUG_DUMP_VARIABLES)
    set_cmake_property(_variableNames VARIABLES)
    foreach (_variableName ${_variableNames})
       message(STATUS "${_variableName}=${${_variableName}}")
    endforeach ()
endmacro()

# Append the given flag to the target property.
# Builds on top of get_target_property() and set_target_properties()
macro(WEBKIT_ADD_TARGET_PROPERTIES _target _property _flags)
    get_target_property(_tmp ${_target} ${_property})
    if (NOT _tmp)
        set(_tmp "")
    endif (NOT _tmp)

    foreach (f ${_flags})
        set(_tmp "${_tmp} ${f}")
    endforeach (f ${_flags})

    set_target_properties(${_target} PROPERTIES ${_property} ${_tmp})
    unset(_tmp)
endmacro()

function(WEBKIT_ADD_TARGET_UNSAFE_BUFFER_WARNINGS _target)
    if (ENABLE_UNSAFE_BUFFER_USAGE_WARNING AND WEBKIT_UNSAFE_BUFFER_WARNING_FLAGS)
        WEBKIT_ADD_TARGET_CXX_FLAGS(${_target} ${WEBKIT_UNSAFE_BUFFER_WARNING_FLAGS})
    endif ()
endfunction()

macro(WEBKIT_POPULATE_LIBRARY_VERSION library_name)
    if (NOT DEFINED ${library_name}_VERSION_MAJOR)
        set(${library_name}_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
    endif ()
    if (NOT DEFINED ${library_name}_VERSION_MINOR)
        set(${library_name}_VERSION_MINOR ${PROJECT_VERSION_MINOR})
    endif ()
    if (NOT DEFINED ${library_name}_VERSION_MICRO)
        set(${library_name}_VERSION_MICRO ${PROJECT_VERSION_MICRO})
    endif ()
    if (NOT DEFINED ${library_name}_VERSION)
        set(${library_name}_VERSION ${PROJECT_VERSION})
    endif ()
endmacro()

macro(WEBKIT_CREATE_SYMLINK target src dest)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ln -sf ${src} ${dest}
        DEPENDS ${dest}
        COMMENT "Create symlink from ${src} to ${dest}")
endmacro()

# Collect the global definitions used by C++ from COMPILE_DEFINITIONS and the
# -D or /D flags in CMAKE_CXX_FLAGS / CMAKE_CXX_FLAGS_<CONFIG>. The Swift clang
# importer must use the same definitions. Normalize MSVC-style /D flags to -D
# because these definitions are forwarded to Swift's clang importer.
# Keep the real compile order so definitions from CMAKE_CXX_FLAGS take precedence
function(_webkit_cxx_preprocessor_definitions _outvar)
    set(_defs "")
    get_directory_property(_dir_defs DIRECTORY "${CMAKE_SOURCE_DIR}/Source" COMPILE_DEFINITIONS)
    foreach (_d IN LISTS _dir_defs)
        # This list becomes a literal clang command line, where COMPILE_LANGUAGE
        # is illegal, so drop the guard _webkit_definitions_for_swift adds. These
        # are C-family definitions and this is a C-family preprocess, so the
        # guard's C-family branch is the right one to take.
        if (_d MATCHES "^\\$<\\$<NOT:\\$<COMPILE_LANGUAGE:Swift>>:(.+)>$")
            set(_d "${CMAKE_MATCH_1}")
        endif ()
        list(APPEND _defs "-D${_d}")
    endforeach ()

    string(TOUPPER "${CMAKE_BUILD_TYPE}" _build_type_upper)
    foreach (_flags IN ITEMS "${CMAKE_CXX_FLAGS}" "${CMAKE_CXX_FLAGS_${_build_type_upper}}")
        if (NOT _flags)
            continue ()
        endif ()
        # Quote-aware, so -DFOO="a b" survives as one token.
        separate_arguments(_tokens NATIVE_COMMAND "${_flags}")
        set(_want_value FALSE)
        foreach (_t IN LISTS _tokens)
            if (_want_value)
                list(APPEND _defs "-D${_t}")
                set(_want_value FALSE)
            elseif (_t STREQUAL "-D" OR _t STREQUAL "/D")
                set(_want_value TRUE)  # The `-D FOO` or `/D FOO` spelling.
            elseif (_t MATCHES "^-D.")
                list(APPEND _defs "${_t}")
            elseif (_t MATCHES "^/D(.+)")
                list(APPEND _defs "-D${CMAKE_MATCH_1}")
            endif ()
        endforeach ()
    endforeach ()

    # Build-system plumbing rather than feature configuration: the importer and
    # the preprocess steps below -include cmakeconfig.h directly, and pulling in
    # config.h through HAVE_CONFIG_H would drag in per-port prefix headers.
    list(FILTER _defs EXCLUDE REGEX "^-D(BUILDING_WITH_CMAKE|HAVE_CONFIG_H)($|=)")
    set(${_outvar} ${_defs} PARENT_SCOPE)
endfunction()

# Collect the -I and -isystem flags in CMAKE_CXX_FLAGS / CMAKE_CXX_FLAGS_<CONFIG>,
# so the preprocess steps below find a header placed ahead of the SDK's, as C++ does.
function(_webkit_cxx_include_flags _outvar)
    set(_includes "")
    string(TOUPPER "${CMAKE_BUILD_TYPE}" _build_type_upper)
    foreach (_flags IN ITEMS "${CMAKE_CXX_FLAGS}" "${CMAKE_CXX_FLAGS_${_build_type_upper}}")
        if (NOT _flags)
            continue ()
        endif ()
        separate_arguments(_tokens NATIVE_COMMAND "${_flags}")
        set(_want_path FALSE)
        foreach (_t IN LISTS _tokens)
            if (_want_path)
                list(APPEND _includes "${_t}")
                set(_want_path FALSE)
            elseif (_t STREQUAL "-I" OR _t STREQUAL "-isystem")
                list(APPEND _includes "${_t}")
                set(_want_path TRUE)
            elseif (_t MATCHES "^(-I|-isystem).")
                list(APPEND _includes "${_t}")
            endif ()
        endforeach ()
    endforeach ()
    set(${_outvar} ${_includes} PARENT_SCOPE)
endfunction()

# Shared clang preprocess prefix for the two functions below, so the clang-cl
# workaround lives in one place. Each caller adds its own flags after this.
function(_webkit_platform_args_clang_prefix _outvar _depfile _mt_target _wtf_include_dir)
    set(_cmd ${CMAKE_CXX_COMPILER})
    if (COMPILER_IS_CLANG_CL)
        # clang-cl's default MSVC driver ignores the GCC-style flags below and
        # treats their operands as inputs. Flip it to the GCC driver.
        list(APPEND _cmd --driver-mode=gcc)
    endif ()
    # Kept on one line: the style checker alphabetizes multi-line list items.
    # RELEASE_WITHOUT_OPTIMIZATIONS avoids wtf/Compiler.h's non-Debug #error.
    list(APPEND _cmd -x c++ -std=c++2b -E -P -dM
        -MD -MF "${_depfile}" -MT "${_mt_target}"
        -D __WK_GENERATING_PLATFORM_ARGS__
        -D RELEASE_WITHOUT_OPTIMIZATIONS
        -I "${_wtf_include_dir}"
        -I "${CMAKE_BINARY_DIR}"
        -include cmakeconfig.h
        -include wtf/Platform.h
    )
    # Custom commands don't get CMAKE_SYSROOT either.
    if (CMAKE_SYSROOT)
        list(APPEND _cmd "--sysroot=${CMAKE_SYSROOT}")
    endif ()
    # Custom commands don't inherit add_compile_options, so mirror the SDK stubs
    # and headers OptionsCocoa.cmake feeds C-family compiles, which Platform.h
    # needs too.
    if (WEBKIT_GENERATED_STUBS_INCLUDE_DIR)
        list(APPEND _cmd -isystem "${WEBKIT_GENERATED_STUBS_INCLUDE_DIR}")
    endif ()
    if (WEBKIT_DERIVED_SDK_HEADERS_DIR)
        list(APPEND _cmd -isystem "${WEBKIT_DERIVED_SDK_HEADERS_DIR}/usr/include"
            -iframework "${WEBKIT_DERIVED_SDK_HEADERS_DIR}/System/Library/Frameworks")
    endif ()
    set(${_outvar} ${_cmd} PARENT_SCOPE)
endfunction()

# Build-time command deriving WEBKIT_PLATFORM_FEATURE_DEFINES_FILE, the generators'
# --defines-file (the truthy feature names), by preprocessing wtf/Platform.h, like
# Xcode's FEATURE_AND_PLATFORM_DEFINES. Generators in any directory may depend on it.
function(webkit_generate_platform_feature_defines_file)
    set(_defines_file "${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE}")
    set(_depfile "${CMAKE_BINARY_DIR}/DerivedSources/platform-feature-defines.d")
    _webkit_platform_args_clang_prefix(_clang_cmd
        "${_depfile}" "${_defines_file}" "${CMAKE_SOURCE_DIR}/Source/WTF")
    # Match what a real C-family compile sees (definitions, frameworks, arch, stubs).
    _webkit_cxx_preprocessor_definitions(_cxx_defs)
    list(APPEND _clang_cmd ${_cxx_defs})
    _webkit_cxx_include_flags(_cxx_includes)
    list(APPEND _clang_cmd ${_cxx_includes})
    if (CMAKE_OSX_SYSROOT)
        list(APPEND _clang_cmd "-isysroot" "${CMAKE_OSX_SYSROOT}"
            "-F" "${CMAKE_BINARY_DIR}"
            ${WEBKIT_SDK_SYSTEM_SEARCH_FLAGS}
            "-iframework" "${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks")
    endif ()
    if (CMAKE_OSX_ARCHITECTURES)
        list(GET CMAKE_OSX_ARCHITECTURES 0 _arch)
        list(APPEND _clang_cmd "-arch" "${_arch}")
    endif ()
    if (WEBKIT_SDK_MIN_VERSION_FLAG)
        list(APPEND _clang_cmd "${WEBKIT_SDK_MIN_VERSION_FLAG}")
    endif ()
    if (WEBKIT_AVAILABILITY_VFS_OVERLAY_FILE)
        list(APPEND _clang_cmd "-ivfsoverlay" "${WEBKIT_AVAILABILITY_VFS_OVERLAY_FILE}")
    endif ()
    # Platform.h reads WebKitAdditions headers; prefer the copies staged into the
    # build directory over the SDK's, and wait for the target that stages them.
    set(_command_deps "")
    if (USE_APPLE_INTERNAL_SDK)
        list(APPEND _clang_cmd "-I" "${WebKitAdditions_FRAMEWORK_HEADERS_DIR}")
        list(APPEND _command_deps WebKitAdditions_CopyHeaders)
    endif ()
    # -fsanitize=* drives ASAN_ENABLED -> ENABLE_IPC_TESTING_API. (NDEBUG and
    # ASSERT_ENABLED come from _webkit_cxx_preprocessor_definitions() above.)
    list(APPEND _clang_cmd ${ENABLED_COMPILER_SANITIZERS})
    # generate-platform-args pipes in its function-like macro probes on stdin.
    list(APPEND _clang_cmd "-")

    set(_script "${CMAKE_SOURCE_DIR}/Source/WTF/Scripts/generate-platform-args")
    add_custom_command(
        OUTPUT "${_defines_file}"
        COMMAND ${Python_EXECUTABLE} "${_script}"
            --print-feature-defines --output "${_defines_file}" -- ${_clang_cmd}
        DEPFILE "${_depfile}"
        DEPENDS "${_script}" "${CMAKE_BINARY_DIR}/cmakeconfig.h" ${_command_deps}
        COMMENT "Deriving generator feature defines from wtf/Platform.h"
        VERBATIM
    )
    # A custom command's rule only exists if a target in its directory uses it.
    add_custom_target(PlatformFeatureDefines DEPENDS "${_defines_file}")
endfunction()

function(_WEBKIT_COMPUTE_SWIFT_SHARED_CLANG_FLAGS _outvar)
    # All Swift C++-interop targets pass the same -Xcc -D set so the clang
    # importer's module-cache hash matches and bmalloc/wtf/SDK PCMs build once.
    # -I/-isystem/-fmodule-map-file/-fvisibility are not in the hash and stay
    # per-target. Per-target target_compile_definitions are intentionally NOT
    # forwarded here; the wrapper no longer mirrors plain -D to -Xcc.
    if (WIN32)
        set(_dllimport_decl "__declspec(dllimport)")
    else ()
        set(_dllimport_decl "")
    endif ()
    # PAL and WebCore are linked into the same DLL as the Swift that calls them
    # unless they are shared libraries. Importing their symbols there makes the
    # linker warn (LNK4217); C++ avoids it with STATICALLY_LINKED_WITH_<target>.
    foreach (_lib IN ITEMS PAL WebCore)
        if (${_lib}_LIBRARY_TYPE STREQUAL "SHARED")
            set(_${_lib}_import_decl "${_dllimport_decl}")
        else ()
            set(_${_lib}_import_decl "")
        endif ()
    endforeach ()
    set(_flags
        -DJS_EXPORT_PRIVATE=${_dllimport_decl}
        -DNODELETE=
        -DPAL_EXPORT=${_PAL_import_decl}
        -DUCHAR_TYPE=char16_t
        -DWEBCORE_EXPORT=${_WebCore_import_decl}
        -DWEBCORE_TESTSUPPORT_EXPORT=
        -DWK_EXPORT=
        -DWTF_EXPORT_PRIVATE=${_dllimport_decl}
        -D__WEBGPU__
    )
    # -fexperimental-bounds-safety-attributes belongs to this hash-normalizing
    # set conceptually, but lives in WebKitSwiftFlags.cmake so it also reaches
    # the Swift targets that never call this function.
    # Every -D the C++ compiles get, so the importer's view of layout-affecting
    # macros (NDEBUG, ASSERT_ENABLED, _LIBCPP_HARDENING_MODE, ...) matches theirs.
    _webkit_cxx_preprocessor_definitions(_cxx_defs)
    list(APPEND _flags ${_cxx_defs})
    # The importer parses headers without -O, so wtf/Compiler.h's non-Debug
    # #error needs silencing wherever NDEBUG is in effect.
    set(_ndebug_defs ${_cxx_defs})
    list(FILTER _ndebug_defs INCLUDE REGEX "^-DNDEBUG($|=)")
    if (_ndebug_defs)
        list(APPEND _flags -DRELEASE_WITHOUT_OPTIMIZATIONS)
    endif ()
    # cmakeconfig.h's ENABLE_/HAVE_/USE_ values are NOT enumerated here. They
    # come in via the per-target @-response file generated by
    # _webkit_generate_platform_swift_args, which preprocesses wtf/Platform.h
    # so the importer sees the same effective definitions C++ TUs do
    # (including Platform.h-derived flags like HAVE_MATERIAL_HOSTING that
    # cmakeconfig.h doesn't track).
    set(${_outvar} ${_flags} PARENT_SCOPE)
endfunction()

# Importer flags in the SDK module cache key to create one shared set of SDK modules.
function(_WEBKIT_SWIFT_SHARED_IMPORTER_OPTIONS _outvar _resp_path _cxx_interop)
    set(_opts "@${_resp_path}")
    if (_cxx_interop)
        list(APPEND _opts ${WEBKIT_SWIFT_CXX_INTEROP_FLAGS})
    endif ()
    if (CMAKE_Swift_COMPILER_TARGET)
        list(APPEND _opts "-clang-target ${CMAKE_Swift_COMPILER_TARGET}")
    endif ()
    _WEBKIT_COMPUTE_SWIFT_SHARED_CLANG_FLAGS(_shared_cc_flags)
    if (NOT _cxx_interop)
        # UCHAR_TYPE is only for C++ and breaks icu's module otherwise.
        list(FILTER _shared_cc_flags EXCLUDE REGEX "^-DUCHAR_TYPE=")
    endif ()
    foreach (_f IN LISTS _shared_cc_flags)
        list(APPEND _opts "-Xcc ${_f}")
    endforeach ()
    set(${_outvar} ${_opts} PARENT_SCOPE)
endfunction()

# For Swift targets without C++ interop so they all share one set of Objective-C SDK modules.
function(webkit_target_add_swift_objc_importer_options _target _resp_path)
    _WEBKIT_SWIFT_SHARED_IMPORTER_OPTIONS(_opts "${_resp_path}" OFF)
    webkit_target_add_swift_options(${_target} ${_opts})
endfunction()

# Generates ${_resp_path}, a swiftc @-response file with the platform-derived
# flags. Mirrors the Xcode "Generate Swift platform args" build phase.
# Format (one token per line): -DNAME for truthy HAVE_/USE_/ENABLE_/
# WTF_PLATFORM_/ASSERT_/LOG_/RELEASE_LOG_ macros from wtf/Platform.h, plus
# -Xcc -DNAME=VALUE for every cmakeconfig.h entry. DEPFILE re-runs it on
# Platform header changes.
function(_webkit_generate_platform_swift_args _target _resp_path)
    set(_depfile "${_resp_path}.d")
    _webkit_platform_args_clang_prefix(_clang_cmd
        "${_depfile}" "${_resp_path}" "${WTF_FRAMEWORK_HEADERS_DIR}")
    if (CMAKE_OSX_SYSROOT)
        list(APPEND _clang_cmd "-isysroot" "${CMAKE_OSX_SYSROOT}"
            ${WEBKIT_SDK_SYSTEM_SEARCH_FLAGS}
            "-iframework" "${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks")
    endif ()
    # Cross toolchains pass --target and --sysroot in CMAKE_CXX_COMPILER_ARG1.
    if (CMAKE_CXX_COMPILER_ARG1)
        separate_arguments(_cxx_compiler_arg1 NATIVE_COMMAND "${CMAKE_CXX_COMPILER_ARG1}")
        list(APPEND _clang_cmd ${_cxx_compiler_arg1})
    endif ()
    if (CMAKE_Swift_COMPILER_TARGET AND NOT CMAKE_CXX_COMPILER_ARG1)
        list(APPEND _clang_cmd "-target" "${CMAKE_Swift_COMPILER_TARGET}")
    endif ()
    if (WEBKIT_ADDITIONS_INCLUDE_PATH)
        list(APPEND _clang_cmd "-I" "${WEBKIT_ADDITIONS_INCLUDE_PATH}")
    endif ()
    set(_command_deps "")
    if (USE_APPLE_INTERNAL_SDK)
        list(APPEND _clang_cmd "-I" "${WebKitAdditions_FRAMEWORK_HEADERS_DIR}")
        list(APPEND _command_deps WebKitAdditions_CopyHeaders)
    endif ()
    # Use the same global definitions as C++ when deriving the Swift compilation arguments.
    _webkit_cxx_preprocessor_definitions(_cxx_defs)
    list(APPEND _clang_cmd ${_cxx_defs})
    # -fsanitize=* drives ASAN_ENABLED etc; keep this preprocess in sync with C++.
    list(APPEND _clang_cmd ${ENABLED_COMPILER_SANITIZERS})
    if (WIN32 AND COMPILER_IS_CLANG_CL)
        # See explanation in generate-platform-args
        list(APPEND _clang_cmd -include version)
    endif ()
    # generate-platform-args pipes in empty input on stdin.
    list(APPEND _clang_cmd "-")

    set(_script "${CMAKE_SOURCE_DIR}/Source/WTF/Scripts/generate-platform-args")
    add_custom_command(
        OUTPUT "${_resp_path}"
        COMMAND ${Python_EXECUTABLE}
            "${_script}"
            --cmake
            --output "${_resp_path}"
            --cmakeconfig "${CMAKE_BINARY_DIR}/cmakeconfig.h"
            ${_stl_feature_macros_arg}
            --
            ${_clang_cmd}
        DEPFILE "${_depfile}"
        DEPENDS
            "${_script}"
            "${CMAKE_BINARY_DIR}/cmakeconfig.h"
            WTF_CopyHeaders
            ${_command_deps}
        COMMENT "Generating ${_target} platform-swift-args.resp"
        VERBATIM
    )
endfunction()

# Generates a swiftc @-response file defining WebKit's custom Swift @available
# macros (TBA, anyAppleOSAndDownlevels, etc.) and adds it to ${_target}.
function(webkit_target_add_swift_availability_macros _target)
    set(_resp_path "${CMAKE_CURRENT_BINARY_DIR}/${_target}.swift-tba-availability-macros.resp")
    # Only the deployment target of the platform being built for is known; the
    # script treats 9999 as the placeholder for the others. Mac Catalyst deploys to
    # an iOS version, like iOS does.
    if (WEBKIT_PLATFORM_MAC)
        set(_target_platform MACOSX)
    elseif (WEBKIT_SDK_IS_TVOS)
        set(_target_platform TVOS)
    elseif (WEBKIT_SDK_IS_WATCHOS)
        set(_target_platform WATCHOS)
    elseif (WEBKIT_SDK_IS_XROS)
        set(_target_platform XROS)
    else ()
        set(_target_platform IPHONEOS)
    endif ()
    set(_env
        PLATFORM_NAME=${WEBKIT_SDK_NAME}
        WK_PLATFORM_NAME=${WK_PLATFORM_NAME}
        LLVM_TARGET_TRIPLE_OS_VERSION=${WEBKIT_SDK_MODULE_OS}${CMAKE_OSX_DEPLOYMENT_TARGET}
    )
    foreach (_platform IN ITEMS MACOSX IPHONEOS TVOS WATCHOS XROS)
        if (_platform STREQUAL _target_platform)
            list(APPEND _env ${_platform}_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET})
        else ()
            list(APPEND _env ${_platform}_DEPLOYMENT_TARGET=9999)
        endif ()
    endforeach ()

    set(_script "${WTF_SCRIPTS_DIR}/generate-swift-availability-macros")
    add_custom_command(
        OUTPUT "${_resp_path}"
        COMMAND ${CMAKE_COMMAND} -E env
            ${_env}
            BUILT_PRODUCTS_DIR=${CMAKE_BINARY_DIR}
            SDKROOT=${CMAKE_OSX_SYSROOT}
            SCRIPT_OUTPUT_FILE_0=${_resp_path}
            WK_LIBRARY_HEADERS_FOLDER_PATH=/usr/local/include
            WK_WEBKITADDITIONS_HEADERS_FOLDER_PATH=${CMAKE_OSX_SYSROOT}/usr/local/include/WebKitAdditions
            bash "${_script}"
        DEPENDS "${_script}" WTF_CopySwiftAvailabilityMacrosScript
        COMMENT "Generating ${_target} Swift availability macros"
        VERBATIM
    )
    add_custom_target(${_target}_SwiftAvailabilityMacros DEPENDS "${_resp_path}")
    add_dependencies(${_target} ${_target}_SwiftAvailabilityMacros)
    webkit_target_add_swift_options(${_target} "@${_resp_path}")
endfunction()

function(_webkit_setup_swift_header_deps _target _stamp _header _resp)
    # Discover _CopyHeaders/_CopyPrivateHeaders/_CopyModules targets for this target
    # and its direct framework dependencies. Called via cmake_language(DEFER CALL ...)
    # so targets declared after WEBKIT_SETUP_SWIFT_AND_GENERATE_SWIFT_CPP_INTEROP_HEADER
    # (e.g. ${_target}_CopyHeaders itself) are visible to if(TARGET ...).
    set(_candidates "${_target}")
    if (DEFINED ${_target}_FRAMEWORKS)
        list(APPEND _candidates ${${_target}_FRAMEWORKS})
    endif ()
    set(_deps "")
    foreach (_lib IN LISTS _candidates)
        foreach (_suffix IN ITEMS _CopyHeaders _CopyPrivateHeaders _CopyModules _GLibAPIHeaders)
            if (TARGET "${_lib}${_suffix}")
                list(APPEND _deps "${_lib}${_suffix}")
            endif ()
        endforeach ()
    endforeach ()
    list(REMOVE_DUPLICATES _deps)

    # Collect all generated (binary-dir) headers/sources that Swift may import.
    # ${_target}_HEADERS and ${_target}_DERIVED_SOURCES are fully populated by
    # the time this deferred function runs. We find those that live under
    # CMAKE_BINARY_DIR (i.e., produced by add_custom_command) and wire them into
    # the ${_target}_SwiftGeneratedDeps placeholder target created at macro time.
    # This covers both the header-emission add_custom_command and the main Swift
    # compilation
    set(_generated_files "")
    foreach (_f IN LISTS ${_target}_HEADERS ${_target}_DERIVED_SOURCES)
        cmake_path(IS_PREFIX CMAKE_BINARY_DIR "${_f}" NORMALIZE _in_build)
        if (_in_build)
            list(APPEND _generated_files "${_f}")
        endif ()
    endforeach ()
    if (_generated_files)
        # File-level DEPENDS must be fixed at target-creation time, so create a
        # separate inner target and chain it into the placeholder.
        add_custom_target(${_target}_SwiftGenFileOrderDeps DEPENDS ${_generated_files})
        add_dependencies(${_target}_SwiftGeneratedDeps ${_target}_SwiftGenFileOrderDeps)
    endif ()
    # Ensure the main Swift compilation also waits for all generated files.
    add_dependencies(${_target} ${_target}_SwiftGeneratedDeps)

    add_custom_target(${_target}_SwiftCxxHeaderStamp DEPENDS ${_stamp})
    add_dependencies(${_target}_SwiftCxxHeader ${_target}_SwiftCxxHeaderStamp)
    if (_deps)
        add_dependencies(${_target}_SwiftCxxHeader ${_deps})
        add_dependencies(${_target}_SwiftGeneratedDeps ${_deps})
    endif ()

    # Pre-CMP0157 CMake compiles .swift files inside ${_target}'s link rule, which is a
    # circular dependency. This workaround retains the old "compile twice" behavior,
    # with the first compilation producing a throw-away .a file for the purpose of
    # generating the C++ interop header.
    if (NOT POLICY CMP0157)
        get_target_property(_swift_srcs ${_target} SOURCES)
        list(FILTER _swift_srcs INCLUDE REGEX "\\.swift$")
        if (_swift_srcs)
            get_target_property(_module_name ${_target} Swift_MODULE_NAME)
            add_library(${_target}_SwiftCompile STATIC EXCLUDE_FROM_ALL ${_swift_srcs})
            set_target_properties(${_target}_SwiftCompile PROPERTIES Swift_MODULE_NAME ${_module_name})
            target_compile_options(${_target}_SwiftCompile PRIVATE $<TARGET_PROPERTY:${_target},COMPILE_OPTIONS>)
            target_compile_definitions(${_target}_SwiftCompile PRIVATE $<TARGET_PROPERTY:${_target},COMPILE_DEFINITIONS>)
            target_include_directories(${_target}_SwiftCompile PRIVATE $<TARGET_PROPERTY:${_target},INCLUDE_DIRECTORIES>)
            # Emit the interop header from the helper only: it is the sole writer
            # of WebKit-Swift-Generated.h.tmp in the legacy path and produces the
            # swiftmodule the copy depends on, so the copy is ordered after the
            # single write. ${_target} deliberately does not emit it here.
            if (DEFINED ${_target}_SWIFT_EMIT_HEADER_FLAGS)
                target_compile_options(${_target}_SwiftCompile PRIVATE ${${_target}_SWIFT_EMIT_HEADER_FLAGS})
            endif ()
            add_dependencies(${_target}_SwiftCompile ${_target}_SwiftGeneratedDeps)
            file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/swift-link)
            set_target_properties(${_target} PROPERTIES Swift_MODULE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/swift-link)
        endif ()
    endif ()

    add_dependencies(${_target}_SwiftInterop ${_target}_SwiftCxxHeader)
endfunction()

function(WEBKIT_QUERY_SWIFT_TARGET_INFO _result _swift_compiler)
    set(_swift_target_info_args "")
    if (CMAKE_Swift_COMPILER_TARGET)
        list(APPEND _swift_target_info_args "-target" "${CMAKE_Swift_COMPILER_TARGET}")
    endif ()
    # Pass -sdk, -resource-dir etc. so the reported paths are the ones from the target.
    if (CMAKE_Swift_FLAGS)
        separate_arguments(_swift_flags NATIVE_COMMAND "${CMAKE_Swift_FLAGS}")
        list(APPEND _swift_target_info_args ${_swift_flags})
    endif ()
    execute_process(
        COMMAND "${_swift_compiler}" -print-target-info ${_swift_target_info_args}
        RESULT_VARIABLE _swift_target_info_result
        OUTPUT_VARIABLE _swift_target_info
        ERROR_VARIABLE _swift_target_info_error
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if (NOT _swift_target_info_result EQUAL 0)
        message(FATAL_ERROR "Failed to query Swift target information: ${_swift_target_info_error}")
    endif ()
    set(${_result} "${_swift_target_info}" PARENT_SCOPE)
endfunction()

macro(WEBKIT_SETUP_SWIFT_AND_GENERATE_SWIFT_CPP_INTEROP_HEADER _target _module_name _interop_module_path _output_header)
    if (SWIFT_REQUIRED)
        set_target_properties(${_target} PROPERTIES Swift_MODULE_NAME ${_module_name})
        # Ask swiftc where to find the header files which support C/C++ builds.
        string(JSON _swift_target_paths GET "${WEBKIT_SWIFT_TARGET_INFO}" "paths")
        string(JSON _swift_runtime_resource_path GET ${_swift_target_paths} "runtimeResourcePath")
        target_include_directories(${_target} SYSTEM AFTER PRIVATE "${_swift_runtime_resource_path}")
        # Swift C++-interop objects auto-link swiftCxx/swiftCxxStdlib; consumers
        # linked by clang++ need this search path to satisfy those directives.
        string(JSON _swift_runtime_library_path GET ${_swift_target_paths} "runtimeLibraryPaths" 0)
        target_link_directories(${_target} INTERFACE "${_swift_runtime_library_path}")
        # Expose the path as a compile definition so the bubblewrap sandbox
        # (BubblewrapLauncher.cpp) can bind-mount it into the child process filesystem.
        webkit_target_compile_definitions(${_target} PRIVATE
            "WEBKIT_SWIFT_STDLIB_LIBRARY_PATH=\"${_swift_runtime_library_path}\"")

        # Assemble arguments which need to be passed to swiftc.
        # The platform-derived feature flags (HAVE_/USE_/ENABLE_/WTF_PLATFORM_/
        # ASSERT_) plus the cmakeconfig.h seed defines for the clang importer
        # are produced as a build-time @-response file. The custom command that
        # writes it is created further down; we just thread the @-flag here so
        # it ends up in the swiftc invocation that CMake assembles from
        # target_compile_options.
        set(_resp_path "${CMAKE_CURRENT_BINARY_DIR}/${_target}.platform-swift-args.resp")
        _WEBKIT_SWIFT_SHARED_IMPORTER_OPTIONS(_swift_options "${_resp_path}" ON)
        # Other options needed by Swift for C++ interop, including the location
        # of the modulemap and hader for WebKit's internal "APIs" which we
        # make available from C++ to Swift.
        # By default the interop module dir goes on Clang's include search path
        # (-Xcc -I) so the C++ interop importer can find module.modulemap there.
        # Targets where the modulemap must remain Swift-only (e.g. WebKit, whose
        # WebKit_Internal would otherwise be loaded twice and conflict with the
        # WebKit_Private framework module — matches Xcode's SWIFT_INCLUDE_PATHS
        # which is also Swift-only) can set
        # ${_target}_SWIFT_INTEROP_MODULE_PATH_SWIFT_ONLY to TRUE.
        if (APPLE)
            # Swift modules extend their underlying ObjC++ module.
            list(APPEND _swift_options "-import-underlying-module")
            # Don't fire the module's own cross-import overlay while compiling it.
            list(APPEND _swift_options "-Xfrontend -disable-cross-import-overlays")
        else ()
            # libstdc++ gates coroutine support in <bits/version.h> behind
            # __glibcxx_want_coroutine.  Swift's Clang 21 compiles <bits/version.h>
            # as a PCM before that flag is set, so __cpp_lib_coroutine stays
            # undefined and std::coroutine_handle is not available.  Pre-defining
            # the flag ensures the PCM gets the right feature-test value.
            # rdar://175928621
            list(APPEND _swift_options "-Xcc -D__glibcxx_want_coroutine=1")
        endif ()
        if (${_target}_SWIFT_INTEROP_MODULE_PATH_SWIFT_ONLY)
            list(APPEND _swift_options "-I${_interop_module_path}")
        else ()
            list(APPEND _swift_options "-Xcc -I${_interop_module_path}")
        endif ()
        # On non-Apple platforms, Swift's embedded clang doesn't automatically search
        # the compiler's C++ standard library headers (e.g. <coroutine> lives in /usr/include/c++/15/).
        # Pass them explicitly so the wtf umbrella module can include them.
        # Exclude GCC's architecture-specific lib directory (e.g. /usr/lib/gcc/aarch64-linux-gnu/15/include):
        # it contains GCC-specific intrinsic headers (arm_neon.h, etc.) that use GCC builtins
        # unknown to Swift's embedded Clang. Clang provides its own compatible versions in its
        # resource directory and will find them automatically without an explicit -I path.
        # Also exclude libstdc++ version-specific dirs (/usr/include/c++/N,
        # /usr/include/<arch>/c++/N, /usr/include/c++/N/backward) when those come from
        # CMAKE_CXX (which may be GCC of a different version than Swift's embedded clang
        # uses). Pinning the cmake-detected libstdc++ version forces both copies into
        # Swift's clang importer and triggers "different definitions in different modules"
        # errors for std::* types. Swift's clang finds its own libstdc++ on Linux.
        # Likewise exclude the host clang's resource directory (e.g.
        # /usr/lib/llvm-18/lib/clang/18/include): it ships its own builtin
        # module.modulemap, and Swift's embedded clang already loads the one from
        # /opt/swift/usr/lib/swift/clang/include. Forwarding both makes every
        # _Builtin_* / opencl_c module get defined twice and aborts -emit-module.
        # Skip this when cross-compiling. The target sysroot already provides these
        # headers, and the list can contain host paths such as /usr/include.
        if (NOT APPLE AND NOT WIN32 AND NOT CMAKE_CROSSCOMPILING)
            foreach (_dir IN LISTS CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
                if (_dir MATCHES "^/usr/lib/gcc/")
                    continue ()
                endif ()
                if (_dir MATCHES "/c\\+\\+/[0-9]+(/|$)")
                    continue ()
                endif ()
                if (_dir MATCHES "/clang/[0-9]+/include(/|$)")
                    continue ()
                endif ()
                list(APPEND _swift_options "-Xcc -I${_dir}")
            endforeach ()
        endif ()
        # We'll use these options both for mainstream cmake invocations of swiftc (here)
        # and for our own invocation to output an interoperability .h file (later).
        _webkit_swift_flag_genexes(_swift_only_options ${_swift_options})
        target_compile_options(${_target} PRIVATE ${_swift_only_options})

        if (WEBKIT_SDK_IS_IOS_FAMILY AND CMAKE_OSX_SYSROOT)
            target_compile_options(${_target} PRIVATE
                # Our just-built frameworks must come before the SDK's
                # PrivateFrameworks so `<WebCore/X.h>` etc. resolve to cmake-built
                # copies. Mirrors Xcode's BUILT_PRODUCTS_DIR precedence over SDK.
                "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xcc -F${CMAKE_LIBRARY_OUTPUT_DIRECTORY}>"
                "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-F ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}>"
                "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xcc -iframework${CMAKE_OSX_SYSROOT}/System/Library/PrivateFrameworks>")
            # FIXME: Logic should probably be folded into FindICU module.
            if (EXISTS "${CMAKE_OSX_SYSROOT}/usr/local/include/unicode_private.modulemap")
                target_compile_options(${_target} PRIVATE
                    "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xcc -isystem${CMAKE_OSX_SYSROOT}/usr/local/include>"
                    "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xcc -fmodule-map-file=${CMAKE_OSX_SYSROOT}/usr/local/include/unicode_private.modulemap>")
            endif ()
        endif ()
        if (WEBKIT_ADDITIONS_COMPILE_PATH)
            target_compile_options(${_target} PRIVATE
                "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xcc -isystem${WEBKIT_ADDITIONS_COMPILE_PATH}>")
        elseif (WEBKIT_ADDITIONS_INCLUDE_PATH)
            target_compile_options(${_target} PRIVATE
                "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xcc -isystem${WEBKIT_ADDITIONS_INCLUDE_PATH}>")
        endif ()
        if (USE_APPLE_INTERNAL_SDK)
            add_dependencies(${_target} WebKitAdditions_CopyHeaders)
        endif ()

        # Empty list means: skip Swift C++ interop header generation entirely.
        # Useful for iOS where some Swift files transitively import broken
        # umbrella modules. https://bugs.webkit.org/show_bug.cgi?id=312083
        set(_skip_swift_cxx_header FALSE)
        if (DEFINED ${_target}_SWIFT_TYPECHECK_SOURCES AND "${${_target}_SWIFT_TYPECHECK_SOURCES}" STREQUAL "")
            set(_skip_swift_cxx_header TRUE)
        endif ()

        cmake_path(APPEND CMAKE_CURRENT_BINARY_DIR include OUTPUT_VARIABLE _header_base_path)
        cmake_path(APPEND _header_base_path ${_output_header} OUTPUT_VARIABLE _header_path)

        cmake_path(GET _header_path FILENAME _header_filename)
        cmake_path(APPEND CMAKE_CURRENT_BINARY_DIR "${_header_filename}.tmp" OUTPUT_VARIABLE _header_tmp_path)
        set(_header_stamp_path "${_header_path}.stamp")
        if (NOT DEFINED ${_target}_SWIFT_EMIT_CLANG_HEADER_MIN_ACCESS)
            set(${_target}_SWIFT_EMIT_CLANG_HEADER_MIN_ACCESS internal)
        endif ()
        # -emit-clang-header-min-access was added in Swift 6.3. Please simplify
        # this once that becomes mandatory.
        if (CMAKE_Swift_COMPILER_VERSION VERSION_GREATER_EQUAL 6.3)
            set(CAN_USE_EMIT_CLANG_HEADER_MIN_ACCESS TRUE)
        endif ()
        # Always create the SwiftCxxHeader placeholder so external callers
        # (e.g. Source/WebKit/CMakeLists.txt's deferred add_dependencies) can
        # reference it even when ${_target}_SWIFT_TYPECHECK_SOURCES is empty
        # and we skip the C++-interop header emission entirely.
        add_custom_target(${_target}_SwiftCxxHeader)
        # Placeholder ordering target. The deferred _webkit_setup_swift_header_deps
        # call populates it with all generated (binary-dir) headers for this target
        # once ${_target}_HEADERS and ${_target}_DERIVED_SOURCES are fully known.
        add_custom_target(${_target}_SwiftGeneratedDeps)
        # Generate the @-response file with platform-derived -D flags. The
        # @-flag itself is already in _swift_options above, which gets fed to
        # target_compile_options via _swift_only_options earlier in the macro.
        _webkit_generate_platform_swift_args(${_target} "${_resp_path}")

        # Create a file whose mtime tracks various build changes that should
        # cause swift's driver to rerun.
        set(_trigger_path "${CMAKE_CURRENT_BINARY_DIR}/${_target}_SwiftRebuildTrigger.swift")
        if (NOT EXISTS "${_trigger_path}")
            file(WRITE "${_trigger_path}" "// Auto-generated; mtime tracks ${_target}'s Swift inputs.\n")
        endif ()

        # Form a flat depfile for the whole module by merging per-object
        # dependencies produced by the driver invocation. Refer to depfile
        # logic in `swift-wrapper.py` for the merge implementation.
        set(_swift_depfile "${CMAKE_CURRENT_BINARY_DIR}/${_target}.swift-deps.d")
        # cmake_transform_depfile warns when the depfile is missing, so seed an
        # empty one for the first build.
        if (NOT EXISTS "${_swift_depfile}")
            file(WRITE "${_swift_depfile}" "")
        endif ()
        set(_compile_stamp "${CMAKE_CURRENT_BINARY_DIR}/${_target}.swift-compile.stamp")
        target_compile_options(${_target} PRIVATE
            # Used by swift-wrapper.py to merge per-object dependencies into a
            # depfile for the whole driver.
            "$<$<COMPILE_LANGUAGE:Swift>:-emit-dependencies>"
            # Controls for swift-wrapper.py's depfile merging logic. Namely,
            # avoid listing metadata files in the depfile output that will
            # always be invalidated.
            "$<$<COMPILE_LANGUAGE:Swift>:--emit-ninja-depfile=${_swift_depfile}>"
            "$<$<COMPILE_LANGUAGE:Swift>:--ninja-depfile-target=${_trigger_path}>"
            "$<$<COMPILE_LANGUAGE:Swift>:--ninja-depfile-exclude=${_trigger_path}>"
            "$<$<COMPILE_LANGUAGE:Swift>:--ninja-depfile-exclude=${_header_tmp_path}>"
            "$<$<COMPILE_LANGUAGE:Swift>:--ninja-depfile-exclude=${_header_path}>"
            "$<$<COMPILE_LANGUAGE:Swift>:--ninja-depfile-exclude=${CMAKE_CURRENT_BINARY_DIR}/${_module_name}.swiftmodule>"
            "$<$<COMPILE_LANGUAGE:Swift>:--emit-compile-stamp=${_compile_stamp}>")
        # The depfile is an input because ninja only ingests one when the edge
        # declaring it runs, and swiftc-wrapper.py writes it after the module
        # compiles. rebuild_trigger.py leaves the trigger's mtime alone on those
        # runs, so the module does not recompile for nothing.
        set(_trigger_touch_deps "${_resp_path}")
        if (NOT (DEFINED ${_target}_SWIFT_INTEROP_SOURCES OR
            _skip_swift_cxx_header))
            list(APPEND _trigger_touch_deps "${_header_stamp_path}")
        endif ()
        add_custom_command(
            OUTPUT "${_trigger_path}"
            DEPENDS ${_trigger_touch_deps} "${_swift_depfile}"
            DEPFILE "${_swift_depfile}"
            COMMAND ${Python_EXECUTABLE}
                "${CMAKE_SOURCE_DIR}/Tools/Scripts/swift/rebuild_trigger.py"
                --trigger "${_trigger_path}"
                --depfile "${_swift_depfile}"
                --stamp "${_compile_stamp}"
                --root "${CMAKE_BINARY_DIR}"
                ${_trigger_touch_deps}
            COMMENT "Propagating ${_target} Swift dependencies"
            VERBATIM
        )
        target_sources(${_target} PRIVATE "${_trigger_path}")
        add_custom_target(${_target}_SwiftRebuildTrigger DEPENDS "${_trigger_path}")

        if (NOT _skip_swift_cxx_header)
            # WebKit-Swift-Generated.h.tmp must be written by exactly one target: the one
            # whose ${_module_name}.swiftmodule the copy command below depends on. A
            # second writer races the copy and fails it sporadically.
            # https://bugs.webkit.org/show_bug.cgi?id=316000
            set(_swift_emit_header_flags
                "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-emit-clang-header-path ${_header_tmp_path}>")
            if (CAN_USE_EMIT_CLANG_HEADER_MIN_ACCESS)
                list(APPEND _swift_emit_header_flags
                    "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xfrontend -emit-clang-header-min-access -Xfrontend ${${_target}_SWIFT_EMIT_CLANG_HEADER_MIN_ACCESS}>"
                    "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-Xfrontend -clang-header-expose-decls=has-expose-attr-or-stdlib>"
                )
            endif ()
            if (POLICY CMP0157)
                # New Swift support: ${_target} is the only Swift compile, so emit here.
                target_compile_options(${_target} PRIVATE ${_swift_emit_header_flags})
            else ()
                # Legacy support compiles the Swift sources twice: in the throw-away
                # ${_target}_SwiftCompile helper (which produces the swiftmodule the
                # copy depends on) and again in ${_target}'s link rule. Emit only from
                # the helper; emitting from ${_target} too would make its link rule
                # write the same temp unordered against the copy and race it. Stashed
                # here, applied to the helper by _webkit_setup_swift_header_deps.
                set(${_target}_SWIFT_EMIT_HEADER_FLAGS "${_swift_emit_header_flags}")
            endif ()
            # swiftc leaves the module's mtime alone when only C++ headers that it imports change, though the
            # header's thunks can; rebuild_trigger.py touches the trigger then.
            add_custom_command(
                OUTPUT ${_header_stamp_path}
                BYPRODUCTS ${_header_path}
                DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/${_module_name}.swiftmodule "${_trigger_path}"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_header_tmp_path} ${_header_path}
                COMMAND ${CMAKE_COMMAND} -E touch ${_header_stamp_path}
                COMMENT "Generating ${_target} Swift-C++ header"
                VERBATIM)

            target_include_directories(${_target} PUBLIC ${_header_base_path})
            # Defer dependency wiring until end-of-directory so if(TARGET ...) inside
            # _webkit_setup_swift_header_deps sees targets declared after this macro
            # call (e.g. ${_target}_CopyHeaders is often created later in the same file).
            cmake_language(DEFER CALL _webkit_setup_swift_header_deps
                "${_target}" "${_header_stamp_path}" "${_header_path}" "${_resp_path}")
        endif ()
    endif ()
endmacro()
