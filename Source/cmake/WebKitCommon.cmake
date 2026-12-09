# -----------------------------------------------------------------------------
# This file is included individually from various subdirectories (JSC, WTF,
# WebCore, WebKit) in order to allow scripts to build only part of WebKit.
# We want to run this file only once.
# -----------------------------------------------------------------------------
if (NOT HAS_RUN_WEBKIT_COMMON)
    set(HAS_RUN_WEBKIT_COMMON TRUE)

    # Preset values are not replayed on auto-reconfigure; if CMake's "compiler
    # changed" path wipes the cache, these silently revert. Stamp them outside
    # the cache and refuse to proceed if any go missing.
    set(WEBKIT_IDENTITY_VARS CMAKE_BUILD_TYPE PORT DEVELOPER_MODE ENABLE_SANITIZERS WEBKIT_SDK_NAME CMAKE_OSX_SYSROOT)
    set(_config_stamp "${CMAKE_BINARY_DIR}/.webkit-config-stamp")
    if (EXISTS "${_config_stamp}")
        file(STRINGS "${_config_stamp}" _stamp_lines)
        foreach (_line IN LISTS _stamp_lines)
            if (_line MATCHES "^([^=]+)=(.*)$")
                set(_var "${CMAKE_MATCH_1}")
                set(_prev "${CMAKE_MATCH_2}")
                if (NOT DEFINED CACHE{${_var}})
                    message(FATAL_ERROR
                        "${_var} is not in the CMake cache, but this build directory was "
                        "previously configured with ${_var}='${_prev}'. The cache was "
                        "probably wiped by an auto-reconfigure (\"You have changed "
                        "variables that require your cache to be deleted\"). Re-run "
                        "'cmake --preset <name>' to restore your configuration, or "
                        "delete the build directory.")
                elseif (NOT "$CACHE{${_var}}" STREQUAL "${_prev}")
                    message(FATAL_ERROR
                        "${_var} changed from '${_prev}' to '$CACHE{${_var}}'. This build "
                        "directory's identity variables must not change after the first "
                        "configure. Delete the build directory and reconfigure.")
                endif ()
            endif ()
        endforeach ()
        unset(_stamp_lines)
    endif ()

    if (NOT CMAKE_BUILD_TYPE)
        message(WARNING "No CMAKE_BUILD_TYPE value specified, defaulting to RelWithDebInfo.")
        set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING "Choose the type of build." FORCE)
    else ()
        message(STATUS "The CMake build type is: ${CMAKE_BUILD_TYPE}")
    endif ()

    # Exporting compile commands is available for Ninja and Makefile generators
    # See https://cmake.org/cmake/help/latest/variable/CMAKE_EXPORT_COMPILE_COMMANDS.html
    if (DEVELOPER_MODE AND (CMAKE_GENERATOR MATCHES "Makefile" OR CMAKE_GENERATOR MATCHES "Ninja"))
        set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    endif ()

    option(ENABLE_JAVASCRIPTCORE "Enable building JavaScriptCore" ON)
    option(ENABLE_WEBCORE "Enable building JavaScriptCore" ON)
    option(ENABLE_WEBKIT "Enable building WebKit" ON)

    if (NOT ENABLE_JAVASCRIPTCORE)
        set(ENABLE_WEBCORE OFF)
    endif ()

    if (NOT ENABLE_WEBCORE)
        set(ENABLE_WEBKIT OFF)
    endif ()

    if (NOT DEFINED ENABLE_TOOLS AND EXISTS "${CMAKE_SOURCE_DIR}/Tools")
        set(ENABLE_TOOLS ON)
    endif ()

    if (NOT DEFINED ENABLE_WEBINSPECTORUI)
        set(ENABLE_WEBINSPECTORUI ON)
    endif ()

    # -----------------------------------------------------------------------------
    # Determine which port will be built
    # -----------------------------------------------------------------------------
    set(ALL_PORTS
        Cocoa
        GTK
        IOS
        JSCOnly
        Mac
        PlayStation
        WPE
        Win
    )
    set(PORT "NOPORT" CACHE STRING "choose which WebKit port to build (one of ${ALL_PORTS})")

    list(FIND ALL_PORTS ${PORT} RET)
    if (${RET} EQUAL -1)
        if (APPLE AND PORT STREQUAL "NOPORT")
            set(PORT "Cocoa" CACHE STRING "choose which WebKit port to build (one of ${ALL_PORTS})" FORCE)
        else ()
            message(FATAL_ERROR "Please choose which WebKit port to build (one of ${ALL_PORTS})")
        endif ()
    endif ()

    # Mac and IOS are aliases for the Cocoa port; the target platform is selected
    # by the SDK (CMAKE_OSX_SYSROOT / WEBKIT_SDK_NAME), not by the port name.
    if (PORT STREQUAL "Mac" OR PORT STREQUAL "IOS")
        set(PORT "Cocoa" CACHE STRING "choose which WebKit port to build (one of ${ALL_PORTS})" FORCE)
    endif ()

    string(TOLOWER ${PORT} WEBKIT_PORT_DIR)

    # -----------------------------------------------------------------------------
    # Check the CMake generator.
    # -----------------------------------------------------------------------------
    # The GTK and WPE ports only support the Ninja generator.
    # Ninja has its own dependency graph, used for dependencies between targets
    if (PORT STREQUAL "GTK" OR PORT STREQUAL "WPE")
        if (NOT CMAKE_GENERATOR MATCHES "Ninja")
            message(FATAL_ERROR "The ${PORT} port requires the Ninja generator, but this build "
                "directory was configured with the \"${CMAKE_GENERATOR}\" generator.\n"
                "Re-run CMake with -GNinja or export CMAKE_GENERATOR=Ninja\n")
        endif ()
    endif ()

    set(_stamp_content "")
    foreach (_var IN LISTS WEBKIT_IDENTITY_VARS)
        if (DEFINED CACHE{${_var}})
            string(APPEND _stamp_content "${_var}=$CACHE{${_var}}\n")
        endif ()
    endforeach ()
    file(WRITE "${_config_stamp}" "${_stamp_content}")
    unset(_stamp_content)
    unset(_config_stamp)

    # -----------------------------------------------------------------------------
    # Determine the compiler
    # -----------------------------------------------------------------------------
    if (${CMAKE_CXX_COMPILER_ID} STREQUAL "Clang" OR ${CMAKE_CXX_COMPILER_ID} STREQUAL "AppleClang")
        set(COMPILER_IS_CLANG ON)
    endif ()

    if (${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
        if (${CMAKE_CXX_COMPILER_VERSION} VERSION_LESS "13.1.0")
            message(FATAL_ERROR "GCC 13.1 or newer is required to build WebKit. Use a newer GCC version or Clang.")
        endif ()
    endif ()

    if (${CMAKE_CXX_COMPILER_ID} STREQUAL "QCC")
        set(COMPILER_IS_QCC ON)
        set(COMPILER_IS_GCC_OR_CLANG ON)
    endif ()

    if (CMAKE_COMPILER_IS_GNUCXX OR COMPILER_IS_CLANG)
        set(COMPILER_IS_GCC_OR_CLANG ON)
    endif ()

    if (MSVC AND COMPILER_IS_CLANG)
        set(COMPILER_IS_CLANG_CL ON)
    endif ()

    # -----------------------------------------------------------------------------
    # Determine the target processor
    # -----------------------------------------------------------------------------
    # Use MSVC_CXX_ARCHITECTURE_ID instead of CMAKE_SYSTEM_PROCESSOR when defined,
    # since the later one just resolves to the host processor on Windows.
    #
    # Likewise, on Apple platforms CMAKE_SYSTEM_PROCESSOR resolves to the host,
    # while CMAKE_OSX_ARCHITECTURES selects the target -- these differ when
    # building x86_64 under Rosetta on an Apple Silicon host. Prefer
    # CMAKE_OSX_ARCHITECTURES when it names a single architecture so that the
    # CPU detection below (and everything keyed off WTF_CPU_*, e.g. the
    # offlineasm backend) matches the code the compiler actually emits. Universal
    # builds (multiple architectures) fall back to CMAKE_SYSTEM_PROCESSOR.
    list(LENGTH CMAKE_OSX_ARCHITECTURES _osx_architectures_count)
    if (MSVC_CXX_ARCHITECTURE_ID)
        string(TOLOWER ${MSVC_CXX_ARCHITECTURE_ID} LOWERCASE_CMAKE_SYSTEM_PROCESSOR)
    elseif (APPLE AND _osx_architectures_count EQUAL 1)
        string(TOLOWER "${CMAKE_OSX_ARCHITECTURES}" LOWERCASE_CMAKE_SYSTEM_PROCESSOR)
    else ()
        string(TOLOWER ${CMAKE_SYSTEM_PROCESSOR} LOWERCASE_CMAKE_SYSTEM_PROCESSOR)
    endif ()
    unset(_osx_architectures_count)
    if (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm|aarch32|cortex-(a(5|7|8|9|1[2-7]|32)|m[0-9]|r[0-9]([^0-9]|$)))"
            AND NOT LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)")
        set(WTF_CPU_ARM 1)
        set(CMAKE_SYSTEM_PROCESSOR "armv7l" CACHE INTERNAL "" FORCE)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|cortex-(a|x|c))")
        if (FORCE_32BIT)
            set(WTF_CPU_ARM 1)
            set(CMAKE_SYSTEM_PROCESSOR "armv7l" CACHE INTERNAL "" FORCE)
        else ()
            set(WTF_CPU_ARM64 1)
        endif ()
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "^mips64")
        set(WTF_CPU_MIPS64 1)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "^mips")
        set(WTF_CPU_MIPS 1)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "(x64|x86_64|amd64)")
        # FORCE_32BIT is set in the build script when --32-bit is passed
        # on a Linux/intel 64bit host. This allows us to produce 32bit
        # binaries without setting the build up as a crosscompilation,
        # which is the only way to modify CMAKE_SYSTEM_PROCESSOR.
        if (FORCE_32BIT)
            set(WTF_CPU_X86 1)
        else ()
            set(WTF_CPU_X86_64 1)
        endif ()
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "(i[3-6]86|x86)")
        set(WTF_CPU_X86 1)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "(ppc|powerpc)")
        set(WTF_CPU_PPC 1)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "ppc64")
        set(WTF_CPU_PPC64 1)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "ppc64le")
        set(WTF_CPU_PPC64LE 1)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "^riscv64")
        set(WTF_CPU_RISCV64 1)
    elseif (LOWERCASE_CMAKE_SYSTEM_PROCESSOR MATCHES "^loongarch64")
        set(WTF_CPU_LOONGARCH64 1)
    else ()
        set(WTF_CPU_UNKNOWN 1)
    endif ()

    # -----------------------------------------------------------------------------
    # Determine the operating system
    # -----------------------------------------------------------------------------
    if (UNIX)
        if (APPLE)
            set(WTF_OS_MACOS 1)
        elseif (CMAKE_SYSTEM_NAME MATCHES "Linux")
            set(WTF_OS_LINUX 1)
        else ()
            set(WTF_OS_UNIX 1)
        endif ()
    elseif (CMAKE_SYSTEM_NAME MATCHES "Windows")
        set(WTF_OS_WINDOWS 1)
    elseif (CMAKE_SYSTEM_NAME MATCHES "Fuchsia")
        set(WTF_OS_FUCHSIA 1)
    else ()
        message(FATAL_ERROR "Unknown OS '${CMAKE_SYSTEM_NAME}'")
    endif ()

    # -----------------------------------------------------------------------------
    # Default library types
    # -----------------------------------------------------------------------------
    # By default, only the highest-level libraries, WebKitLegacy and WebKit, are
    # shared, because properly building shared libraries that depend on each other
    # can be tricky. Override these in Options*.cmake for your port as needed.
    set(bmalloc_LIBRARY_TYPE STATIC)
    set(WTF_LIBRARY_TYPE STATIC)
    set(JavaScriptCore_LIBRARY_TYPE STATIC)
    set(PAL_LIBRARY_TYPE STATIC)
    set(WebCore_LIBRARY_TYPE STATIC)
    set(WebKitLegacy_LIBRARY_TYPE SHARED)
    set(WebKit_LIBRARY_TYPE SHARED)
    set(WebCoreTestSupport_LIBRARY_TYPE STATIC)

    if (NOT APPLE)
        # ld on Apple platforms creates position-independent code by default
        # where it's needed (e.g. main executables), and rejects the linker
        # flag on other operations such as merging object files.
        set(CMAKE_POSITION_INDEPENDENT_CODE True)
    endif ()

    # -----------------------------------------------------------------------------
    # Install JavaScript shell
    # -----------------------------------------------------------------------------
    option(SHOULD_INSTALL_JS_SHELL "generate an installation rule to install the built JavaScript shell")

    # -----------------------------------------------------------------------------
    # Default output directories, which can be overwritten by ports
    #------------------------------------------------------------------------------
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

    # -----------------------------------------------------------------------------
    # Find common packages (used by all ports)
    # -----------------------------------------------------------------------------
    if (WIN32)
        list(APPEND CMAKE_PROGRAM_PATH $ENV{SystemDrive}/cygwin/bin)
    endif ()

    # TODO Enforce version requirement for perl
    find_package(Perl 5.10.0 REQUIRED)
    find_package(PerlModules COMPONENTS English FindBin JSON::PP REQUIRED)

    # This module looks preferably for version 3 of Python. If not found, version 2 is searched.
    find_package(Python COMPONENTS Interpreter REQUIRED)
    # Set the variable with uppercase name to keep compatibility with code and users expecting it.
    set(PYTHON_EXECUTABLE ${Python_EXECUTABLE} CACHE FILEPATH "Path to the Python interpreter")

    # We only need the Ruby interpreter (to run .rb generators), not the dev
    # package, so find the executable and query its version directly instead of
    # paying find_package(Ruby)'s config probing (a dozen ruby subprocesses).
    message(CHECK_START "Ruby interpreter executable")
    # Honor a pinned interpreter passed as -DRUBY_EXECUTABLE=... (the legacy name
    # find_package(Ruby) accepted; some bots use it to avoid a broken PATH ruby).
    if (RUBY_EXECUTABLE AND NOT Ruby_EXECUTABLE)
        set(Ruby_EXECUTABLE "${RUBY_EXECUTABLE}" CACHE FILEPATH "Path to the Ruby interpreter")
    endif ()
    find_program(Ruby_EXECUTABLE NAMES ruby)
    if (Ruby_EXECUTABLE)
        execute_process(
            COMMAND "${Ruby_EXECUTABLE}" -e "print RUBY_VERSION"
            OUTPUT_VARIABLE Ruby_VERSION
            OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE _ruby_version_result)
        if (NOT _ruby_version_result EQUAL 0)
            set(Ruby_VERSION "")
        endif ()
        unset(_ruby_version_result)
    endif ()
    if (Ruby_EXECUTABLE AND Ruby_VERSION)
        if (Ruby_VERSION VERSION_LESS 2.5)
            message(CHECK_FAIL "${Ruby_EXECUTABLE} (version: ${Ruby_VERSION}, minimum required 2.5)")
            set(Ruby_EXECUTABLE NOTFOUND)
        else ()
            message(CHECK_PASS "${Ruby_EXECUTABLE} (version: ${Ruby_VERSION})")
        endif ()
    else ()
        message(CHECK_FAIL "not found")
    endif ()
    if (NOT Ruby_EXECUTABLE)
        message(FATAL_ERROR "Ruby 2.5 or higher is required.")
    endif ()

    # -----------------------------------------------------------------------------
    # Helper macros and feature defines
    # -----------------------------------------------------------------------------

    # To prevent multiple inclusion, most modules should be included once here.
    include(CheckCCompilerFlag)
    include(CheckCSourceCompiles)
    include(CheckCXXCompilerFlag)
    include(CheckCXXSourceCompiles)
    include(CheckFunctionExists)
    include(CheckIncludeFile)
    include(CheckSymbolExists)
    include(CheckStructHasMember)
    include(CheckTypeSize)
    include(CMakeDependentOption)
    include(CMakeParseArguments)
    include(CMakePushCheckState)
    include(ProcessorCount)

    include(WebKitPackaging)
    include(WebKitHeaderMap)
    include(WebKitMacros)
    include(WebKitSwiftPrewarm)
    include(WebKitFS)
    include(WebKitCCache)
    include(WebKitCompilerFlags)
    include(WebKitStaticAnalysis)
    include(WebKitFeatures)
    include(WebKitEntitlements)
    include(WebKitInfoPlist)

    if (USE_APPLE_INTERNAL_SDK)
        list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/../Internal/WebKit/WebKitAdditions/CMake")
        include(WebKitAdditions)
    endif ()

    include(OptionsCommon)
    include(Options${PORT})

    # These have to come after Options${PORT} to see ENABLE_JAVASCRIPTCORE_TOOLS and ENABLE_JAVASCRIPTCORE_TOOLS_HEAP.
    if (ENABLE_JAVASCRIPTCORE_TOOLS AND NOT APPLE)
        # This helps us catch obsolete images.
        add_link_options("LINKER:--build-id")
    endif ()
    if (ENABLE_JAVASCRIPTCORE_TOOLS_HEAP)
        if (NOT ENABLE_JAVASCRIPTCORE_TOOLS)
            message(WARNING "libJavaScriptCoreTools heap analysis is off because ENABLE_JAVASCRIPTCORE_TOOLS is off.")
            set(ENABLE_JAVASCRIPTCORE_TOOLS_HEAP OFF)
        else ()
            find_package(LLDB 21)
            if (NOT LLDB_FOUND)
                if (APPLE)
                    message(WARNING "libJavaScriptCoreTools heap analysis is off because liblldb 21 or newer was not found. Unpack the lib/liblldb* and include/lldb of "
                        "https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/LLVM-21.1.8-macOS-ARM64.tar.xz "
                        "into ~/Library/Developer, or set LLDB_ROOT to an install of it.")
                else ()
                    message(WARNING "libJavaScriptCoreTools heap analysis is off because liblldb 21 or newer was not found. Install liblldb-21-dev, or a newer liblldb-*-dev, with apt.")
                endif ()
                set(ENABLE_JAVASCRIPTCORE_TOOLS_HEAP OFF)
            endif ()
        endif ()
    endif ()
    SET_AND_EXPOSE_TO_BUILD(ENABLE_LIB_JSC_TOOLS_HEAP ${ENABLE_JAVASCRIPTCORE_TOOLS_HEAP})
    if (ENABLE_JAVASCRIPTCORE_TOOLS_HEAP)
        if (DEBUG_FISSION)
            message(FATAL_ERROR "ENABLE_JAVASCRIPTCORE_TOOLS_HEAP needs DEBUG_FISSION=OFF: liblldb does not read split DWARF.")
        endif ()
        # Off Darwin, clang otherwise emits a class's full definition only in the
        # compile unit that emits its vtable or constructor, which may be in
        # another image, leaving liblldb a declaration with no size.
        WEBKIT_APPEND_GLOBAL_COMPILER_FLAGS(-fstandalone-debug)
        add_compile_definitions(PAS_BMALLOC_HIDDEN=0)
    elseif (COMPILER_IS_GCC_OR_CLANG)
        # Heap analysis cannot have these. -dwarf-linkage-names=Abstract keeps
        # DW_AT_linkage_name only on the abstract DIEs of inlined functions.
        # Global variables and every other function lose it, so liblldb can find
        # neither a global root's variable nor a vtable destructor's class from
        # their mangled symbol names. -gsimple-template-names leaves template
        # arguments out of DW_AT_name, and liblldb then takes some instances of
        # a class template for others, such as the class of a destructor's `this`.
        WEBKIT_PREPEND_GLOBAL_COMPILER_FLAGS(-gsimple-template-names)
        WEBKIT_PREPEND_GLOBAL_COMPILER_FLAGS("-mllvm -dwarf-linkage-names=Abstract")
    endif ()

    # This has to come after Options${PORT} to see any ENABLE_THREAD_SAFETY_WARNING.
    if (ENABLE_THREAD_SAFETY_WARNING)
        WEBKIT_PREPEND_GLOBAL_CXX_FLAGS(-Wthread-safety)
    endif ()

    include(WebKitSwiftFlags)

    # Check gperf after including OptionsXXX.cmake since gperf is required only when ENABLE_WEBCORE is true,
    # and ENABLE_WEBCORE is configured in OptionsXXX.cmake.
    if (ENABLE_WEBCORE)
        # TODO Enforce version requirement for gperf
        find_package(Gperf 3.0.1 REQUIRED)
    endif ()

    # -------------------------------------------------------------------------
    # PGO (Profile-Guided Optimization) support
    # -------------------------------------------------------------------------
    if (ENABLE_LLVM_PROFILE_GENERATION AND NOT COMPILER_IS_CLANG)
        message(FATAL_ERROR "ENABLE_LLVM_PROFILE_GENERATION requires Clang.")
    endif ()

    if (USE_PGO_PROFILE AND NOT COMPILER_IS_CLANG)
        message(FATAL_ERROR "USE_PGO_PROFILE requires Clang.")
    endif ()

    # Phase 1: Profile Generation - build instrumented binary that writes .profraw files
    if (ENABLE_LLVM_PROFILE_GENERATION AND COMPILER_IS_CLANG AND NOT MSVC)
        include(CheckCXXSourceCompiles)
        cmake_push_check_state()
        set(CMAKE_REQUIRED_FLAGS "-fprofile-generate")
        set(CMAKE_REQUIRED_LINK_OPTIONS "-fprofile-generate")
        check_cxx_source_compiles("int main() { return 0; }" HAVE_CLANG_PROFILE_RUNTIME)
        cmake_pop_check_state()

        if (NOT HAVE_CLANG_PROFILE_RUNTIME)
            message(FATAL_ERROR
                "ENABLE_LLVM_PROFILE_GENERATION requires the Clang profile runtime (libclang_rt.profile).\n"
                "Install it or disable PGO with: -DENABLE_LLVM_PROFILE_GENERATION=OFF")
        endif ()

        set(PGO_PROFILE_DIR "" CACHE PATH "Runtime directory for PGO profile output. Leave empty for clang default.")

        if (PGO_PROFILE_DIR)
            set(PGO_COMPILE_OPTIONS "-fprofile-generate=${PGO_PROFILE_DIR}" CACHE INTERNAL "")
        else ()
            set(PGO_COMPILE_OPTIONS "-fprofile-generate" CACHE INTERNAL "")
        endif ()

        # LTO builds error out on duplicate __llvm_profile_filename definitions.
        set(PGO_LINK_FLAGS "${PGO_COMPILE_OPTIONS}")
        if (LD_SUPPORTS_ALLOW_MULTIPLE_DEFINITION)
            add_link_options("LINKER:--allow-multiple-definition")
        endif ()
        string(PREPEND CMAKE_EXE_LINKER_FLAGS "${PGO_LINK_FLAGS} ")
        string(PREPEND CMAKE_SHARED_LINKER_FLAGS "${PGO_LINK_FLAGS} ")
        string(PREPEND CMAKE_MODULE_LINKER_FLAGS "${PGO_LINK_FLAGS} ")

        if (PGO_PROFILE_DIR)
            message(STATUS "PGO profile generation enabled. Profile output: ${PGO_PROFILE_DIR}")
        else ()
            message(STATUS "PGO profile generation enabled. Using clang default profile output.")
        endif ()
        message(STATUS "  Override at runtime with: LLVM_PROFILE_FILE=/your/path/%p_%m.profraw")
    endif ()

    # Phase 2: Profile Use - build optimized binary using collected profile data.
    # This is the generic single-profile path for most ports. On Apple internal SDK
    # builds, the WebKitAdditions overlay applies per-framework profiles instead,
    # so skip there.
    if (USE_PGO_PROFILE AND COMPILER_IS_CLANG AND NOT MSVC AND NOT USE_APPLE_INTERNAL_SDK)
        set(PGO_PROFILE_PATH "" CACHE FILEPATH "Path to merged .profdata file for PGO")
        if (NOT PGO_PROFILE_PATH)
            message(FATAL_ERROR "USE_PGO_PROFILE is ON but PGO_PROFILE_PATH is not set")
        endif ()
        if (NOT EXISTS "${PGO_PROFILE_PATH}")
            message(FATAL_ERROR "PGO_PROFILE_PATH does not exist: ${PGO_PROFILE_PATH}")
        endif ()

        # profile counter mismatches (e.g., source changed since profiling) trigger backend-plugin warnings,
        # which would break the build with our usage of -Werror in CI
        WEBKIT_PREPEND_GLOBAL_COMPILER_FLAGS("-fprofile-use=${PGO_PROFILE_PATH}" "-Wno-error=backend-plugin")
        string(PREPEND CMAKE_EXE_LINKER_FLAGS "-fprofile-use=${PGO_PROFILE_PATH} ")
        string(PREPEND CMAKE_SHARED_LINKER_FLAGS "-fprofile-use=${PGO_PROFILE_PATH} ")
        string(PREPEND CMAKE_MODULE_LINKER_FLAGS "-fprofile-use=${PGO_PROFILE_PATH} ")

        message(STATUS "PGO profile use enabled with: ${PGO_PROFILE_PATH}")
    endif ()

    # -----------------------------------------------------------------------------
    # Generate a usable compile_commands.json when using unified builds
    # -----------------------------------------------------------------------------
    # Ideally this would be done during configure or generation, but CMake doesn't
    # produce compile_commands.json until generation has ended. Having a build
    # target that processes it is the next best thing we can do.
    if (CMAKE_EXPORT_COMPILE_COMMANDS)
        if (ENABLE_UNIFIED_BUILDS)
            # compile_commands.json
            add_custom_command(
                OUTPUT  ${CMAKE_BINARY_DIR}/DeveloperTools/compile_commands.json
                DEPENDS ${CMAKE_SOURCE_DIR}/Tools/Scripts/rewrite-compile-commands
                        ${CMAKE_BINARY_DIR}/compile_commands.json
                COMMAND ${Python_EXECUTABLE}
                        ${CMAKE_SOURCE_DIR}/Tools/Scripts/rewrite-compile-commands
                        ${CMAKE_BINARY_DIR}/compile_commands.json
                        ${CMAKE_BINARY_DIR}/DeveloperTools/compile_commands.json
                        ${CMAKE_SOURCE_DIR}
                        ${CMAKE_BINARY_DIR}
                VERBATIM
            )
        else ()
            # Create a simple symlink in DeveloperTools/compile_commands.json so that
            # it can be relied upon regardless of unified or non-unified builds.
            set(COMPILE_COMMANDS_PATH "../compile_commands.json")
            cmake_path(NATIVE_PATH COMPILE_COMMANDS_PATH COMPILE_COMMANDS_PATH)
            add_custom_command(
                OUTPUT  ${CMAKE_BINARY_DIR}/DeveloperTools/compile_commands.json
                DEPENDS ${CMAKE_BINARY_DIR}/compile_commands.json
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                        ${COMPILE_COMMANDS_PATH}
                        ${CMAKE_BINARY_DIR}/DeveloperTools/compile_commands.json
                VERBATIM
            )
        endif ()
        add_custom_target(RewriteCompileCommands
            ALL
            DEPENDS ${CMAKE_BINARY_DIR}/DeveloperTools/compile_commands.json
        )
    endif ()

    # CLANGD_AUTO_SETUP defaults to ON if ENABLE_DEVELOPER_MODE or if building inside <SOURCE>/WebKitBuild
    set(webkitbuild_dir ${CMAKE_SOURCE_DIR}/WebKitBuild)
    cmake_path(IS_PREFIX webkitbuild_dir ${CMAKE_BINARY_DIR} NORMALIZE building_inside_WebKitBuild)
    if (building_inside_WebKitBuild OR ENABLE_DEVELOPER_MODE)
        set(clangd_auto_setup_default ON)
    else ()
        set(clangd_auto_setup_default OFF)
    endif ()
    cmake_dependent_option(CLANGD_AUTO_SETUP
        "Install a .clangd configuration file and a compile_commands.json symlink
         in the root of the source tree to have out-of-the-box code completion
         in editors."
        ${clangd_auto_setup_default}
        CMAKE_EXPORT_COMPILE_COMMANDS
        OFF
    )

    if (CLANGD_AUTO_SETUP)
        # update-compile-commands-symlink.conf
        add_custom_command(
            OUTPUT ${CMAKE_SOURCE_DIR}/update-compile-commands-symlink.conf
            DEPENDS ${TOOLS_DIR}/clangd/update-compile-commands-symlink-conf
                    ${TOOLS_DIR}/clangd/update-compile-commands-symlink.conf.example
            COMMAND ${Python_EXECUTABLE}
                    ${TOOLS_DIR}/clangd/update-compile-commands-symlink-conf
                    ${TOOLS_DIR}/clangd/update-compile-commands-symlink.conf.example
                    ${CMAKE_SOURCE_DIR}/update-compile-commands-symlink.conf
            VERBATIM
        )
        # compile_commands.json
        set(_compile_commands_symlink_stamp ${CMAKE_BINARY_DIR}/DeveloperTools/compile_commands_symlink.stamp)
        add_custom_command(
            OUTPUT ${_compile_commands_symlink_stamp}
            DEPENDS ${CMAKE_BINARY_DIR}/DeveloperTools/compile_commands.json
                    ${CMAKE_SOURCE_DIR}/update-compile-commands-symlink.conf
            COMMAND ${Python_EXECUTABLE}
                    ${TOOLS_DIR}/clangd/update-compile-commands-symlink
                    ${CMAKE_SOURCE_DIR}/compile_commands.json
                    ${CMAKE_SOURCE_DIR}/update-compile-commands-symlink.conf
            COMMAND ${CMAKE_COMMAND} -E touch ${_compile_commands_symlink_stamp}
            VERBATIM
        )
        add_custom_target(UpdateCompileCommandsSymlink ALL
            DEPENDS ${_compile_commands_symlink_stamp}
        )
        # .clangd
        add_custom_command(
            OUTPUT ${CMAKE_SOURCE_DIR}/.clangd
            DEPENDS ${TOOLS_DIR}/clangd/update-clangd-config
                    ${TOOLS_DIR}/clangd/clangd-config.yaml.tpl
            COMMAND ${Python_EXECUTABLE}
                    ${TOOLS_DIR}/clangd/update-clangd-config
                    ${TOOLS_DIR}/clangd/clangd-config.yaml.tpl
                    ${CMAKE_SOURCE_DIR}/.clangd
            VERBATIM
        )
        add_custom_target(UpdateClangdConf
            ALL
            DEPENDS ${CMAKE_SOURCE_DIR}/.clangd
        )
    endif ()

    # -----------------------------------------------------------------------------
    # Record the build settings for later commands
    # -----------------------------------------------------------------------------
    # run-safari, run-webkit-tests and the apps built above WebKit resolve a build
    # through the settings in the base product directory, which only build-webkit
    # and set-webkit-configuration write. A tree configured or built straight from
    # a preset records them too, so that the build made last is the one those
    # commands resolve. set-webkit-configuration stays the only writer of the files.
    execute_process(
        COMMAND ${PERL_EXECUTABLE} ${CMAKE_SOURCE_DIR}/Tools/Scripts/webkit-build-directory --top-level
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        OUTPUT_VARIABLE _base_product_dir
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _base_product_dir_result
    )
    if (_base_product_dir_result EQUAL 0)
        get_filename_component(_base_product_dir "${_base_product_dir}" REALPATH)
    else ()
        set(_base_product_dir "")
    endif ()

    cmake_path(GET CMAKE_BINARY_DIR FILENAME _configuration_directory)
    cmake_path(GET CMAKE_BINARY_DIR PARENT_PATH _tree_directory)
    cmake_path(GET _tree_directory PARENT_PATH _tree_base_dir)
    get_filename_component(_tree_base_dir "${_tree_base_dir}" REALPATH)

    # A sanitizer or a forced optimization level builds into a directory of its
    # own, whichever configuration it was built in, so there the configuration is
    # the build type and everywhere else it is the directory, which is what has
    # to be resolved. A preset describes its build completely, so the settings it
    # does not use are cleared rather than left at whatever was recorded before.
    if (CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(_build_type_configuration --debug)
    else ()
        set(_build_type_configuration --release)
    endif ()

    set(_recorded_settings "")
    if (_configuration_directory STREQUAL "Release")
        set(_recorded_settings --release --no-asan --no-tsan --force-opt=none)
    elseif (_configuration_directory STREQUAL "Debug")
        set(_recorded_settings --debug --no-asan --no-tsan --force-opt=none)
    elseif (_configuration_directory STREQUAL "DebugO3")
        set(_recorded_settings --debug --no-asan --no-tsan --force-opt=O3)
    elseif (_configuration_directory STREQUAL "ASan")
        set(_recorded_settings ${_build_type_configuration} --asan --no-tsan --force-opt=none)
    elseif (_configuration_directory STREQUAL "TSan")
        set(_recorded_settings ${_build_type_configuration} --tsan --no-asan --force-opt=none)
    endif ()

    if (NOT _base_product_dir)
        message(STATUS "Not recording the build settings: the base product directory could not be resolved")
    elseif (NOT _tree_base_dir STREQUAL _base_product_dir)
        message(STATUS "Not recording the build settings: ${CMAKE_BINARY_DIR} is not in ${_base_product_dir}")
    elseif (NOT _recorded_settings)
        message(STATUS "Not recording the build settings: set-webkit-configuration has no setting for the ${_configuration_directory} configuration")
    else ()
        # Write the settings when this tree is configured and when it is built, so
        # that later commands find the tree built last.
        #
        # Best-effort: set-webkit-configuration dies in some legitimate
        # environments (an OpenSource-only checkout using an internal SDK).
        # Do not fail the configure, and only add the target when recording
        # worked, so that the same failure does not just move to the first
        # build.
        set(_record_settings_command
            ${PERL_EXECUTABLE} ${CMAKE_SOURCE_DIR}/Tools/Scripts/set-webkit-configuration
            --cmake ${_recorded_settings}
        )
        execute_process(
            COMMAND ${_record_settings_command}
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
            RESULT_VARIABLE _record_settings_result
            ERROR_VARIABLE _record_settings_error
        )
        if (NOT _record_settings_result EQUAL 0)
            message(STATUS "Not recording the build settings: set-webkit-configuration failed: ${_record_settings_error}")
        else ()
            # Recording a setting, in any tree, makes the directory newer than this stamp.
            set(_record_settings_stamp ${CMAKE_BINARY_DIR}/CMakeFiles/RecordBuildSettings.stamp)
            add_custom_command(
                OUTPUT ${_record_settings_stamp}
                DEPENDS ${_base_product_dir}
                COMMAND ${_record_settings_command}
                COMMAND ${CMAKE_COMMAND} -E touch ${_record_settings_stamp}
                WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                COMMENT "Recording the build settings for later commands"
                VERBATIM
            )
            add_custom_target(RecordBuildSettings ALL
                DEPENDS ${_record_settings_stamp}
            )
        endif ()
    endif ()

    # -----------------------------------------------------------------------------
    # Job pool to avoid running too many memory hungry processes
    # -----------------------------------------------------------------------------
    if (DEFINED ENV{WEBKIT_NINJA_LINK_MAX})
        list(APPEND WK_POOLS "link_pool_jobs=$ENV{WEBKIT_NINJA_LINK_MAX}")
    elseif (APPLE OR ${CMAKE_BUILD_TYPE} STREQUAL "Release" OR ${CMAKE_BUILD_TYPE} STREQUAL "MinSizeRel")
        list(APPEND WK_POOLS link_pool_jobs=4)
    else ()
        list(APPEND WK_POOLS link_pool_jobs=2)
    endif ()
    set(CMAKE_JOB_POOL_LINK link_pool_jobs)
    if (DEFINED ENV{WEBKIT_NINJA_COMPILE_MAX})
        list(APPEND WK_POOLS "compile_pool_jobs=$ENV{WEBKIT_NINJA_COMPILE_MAX}")
        set(CMAKE_JOB_POOL_COMPILE compile_pool_jobs)
    endif ()
    set_property(GLOBAL PROPERTY JOB_POOLS ${WK_POOLS})

    # -----------------------------------------------------------------------------
    # Create derived sources directories
    # -----------------------------------------------------------------------------

    file(MAKE_DIRECTORY ${WTF_DERIVED_SOURCES_DIR})
    file(MAKE_DIRECTORY ${JavaScriptCore_DERIVED_SOURCES_DIR})

    if (ENABLE_WEBCORE)
        file(MAKE_DIRECTORY ${PAL_DERIVED_SOURCES_DIR})
        file(MAKE_DIRECTORY ${WebCore_DERIVED_SOURCES_DIR})
    endif ()

    if (ENABLE_WEBKIT)
        file(MAKE_DIRECTORY ${WebKit_DERIVED_SOURCES_DIR})
    endif ()

    if (ENABLE_WEBKIT_LEGACY)
        file(MAKE_DIRECTORY ${WebKitLegacy_DERIVED_SOURCES_DIR})
    endif ()

    if (ENABLE_WEBDRIVER)
        file(MAKE_DIRECTORY ${WebDriver_DERIVED_SOURCES_DIR})
    endif ()

    # -----------------------------------------------------------------------------
    # config.h
    # -----------------------------------------------------------------------------
    CREATE_CONFIGURATION_HEADER()
endif ()
