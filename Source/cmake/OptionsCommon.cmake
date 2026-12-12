set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPERIMENTAL_CXX_MODULE_DYNDEP OFF)

webkit_add_compile_definitions(BUILDING_WITH_CMAKE=1)
webkit_add_compile_definitions(BUILDING_WEBKIT=1)
webkit_add_compile_definitions(HAVE_CONFIG_H=1)
webkit_add_compile_definitions(PAS_BMALLOC=1)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
define_property(TARGET PROPERTY FOLDER INHERITED BRIEF_DOCS "folder" FULL_DOCS "IDE folder name")

# NB: We can't use CMAKE_HOST_SYSTEM_PROCESSOR as its value is on armv8l is
# "aarch64". Also, `uname` is not available on Windows, but Windows doesn't
# currently use this variable.
execute_process(COMMAND uname -m OUTPUT_VARIABLE WTF_HOST_SYSTEM_MACHINE OUTPUT_STRIP_TRAILING_WHITESPACE)

if ("${WTF_HOST_SYSTEM_MACHINE}" MATCHES "^armv[78]")
    set(BUILDING_ON_32_BITS TRUE)
else ()
    set(BUILDING_ON_32_BITS FALSE)
endif ()

set(LLD_UNUSABLE_BECAUSE_OF_ADDRESS_SPACE_EXHAUSTION ${BUILDING_ON_32_BITS})

# Use ld.lld when building with LTO, or for debug builds, if available.
# FIXME: With CMake 3.22+ full conditional syntax can be used in
#        cmake_dependent_option()
if (LTO_MODE OR DEVELOPER_MODE AND (NOT LLD_UNUSABLE_BECAUSE_OF_ADDRESS_SPACE_EXHAUSTION))
    set(TRY_USE_LD_LLD ON)
endif ()
CMAKE_DEPENDENT_OPTION(USE_LD_LLD "Use LLD linker" ON
                       "TRY_USE_LD_LLD;NOT WIN32" OFF)
if (USE_LD_LLD)
    execute_process(COMMAND ${CMAKE_C_COMPILER} -fuse-ld=lld -Wl,--version ERROR_QUIET OUTPUT_VARIABLE LD_VERSION)
    if (LD_VERSION MATCHES "(^|[ \t])LLD ")
        # Swift's spelling of -fuse-ld= is different.
        add_link_options(
            "$<$<NOT:$<LINK_LANGUAGE:Swift>>:-fuse-ld=lld>"
            "$<$<LINK_LANGUAGE:Swift>:-use-ld=lld>")
        # The probes below use the C compiler spelling of -fuse-ld
        # unconditionally.
        set(LD_PROBE_FLAGS "-fuse-ld=lld")
    else ()
        set(USE_LD_LLD OFF)
    endif ()
endif ()

# Determine which linker is being used with the chosen linker flags.
separate_arguments(LD_VERSION_COMMAND UNIX_COMMAND
    "${CMAKE_C_COMPILER} ${CMAKE_EXE_LINKER_FLAGS} ${LD_PROBE_FLAGS} -Wl,--version"
)
execute_process(
    COMMAND ${LD_VERSION_COMMAND}
    OUTPUT_VARIABLE LD_VERSION
    ERROR_QUIET
)
unset(LD_VERSION_COMMAND)

separate_arguments(LD_USAGE_COMMAND UNIX_COMMAND
    "${CMAKE_C_COMPILER} ${CMAKE_EXE_LINKER_FLAGS} ${LD_PROBE_FLAGS} -Wl,--help"
)
execute_process(
  COMMAND ${LD_USAGE_COMMAND}
  OUTPUT_VARIABLE LD_USAGE
    ERROR_QUIET
)
unset(LD_USAGE_COMMAND)

set(LD_SUPPORTS_SPLIT_DEBUG TRUE)
set(LD_SUPPORTS_THIN_ARCHIVES TRUE)
if (LD_VERSION MATCHES "(^|[ \t])LLD ")
    set(LD_VARIANT LLD)
elseif (LD_VERSION MATCHES "^mold ")
    set(LD_VARIANT MOLD)
elseif (LD_VERSION MATCHES "^GNU gold ")
    set(LD_VARIANT GOLD)
elseif (LD_VERSION MATCHES "^GNU ld ")
    set(LD_VARIANT BFD)
    set(LD_SUPPORTS_GDB_INDEX FALSE)
else ()
    set(LD_VARIANT UNKNOWN)
    set(LD_SUPPORTS_SPLIT_DEBUG FALSE)
    set(LD_SUPPORTS_THIN_ARCHIVES FALSE)
endif ()
unset(LD_VERSION)

set(LD_SUPPORTS_GDB_INDEX FALSE)
set(LD_SUPPORTS_DISABLE_NEW_DTAGS FALSE)
set(LD_SUPPORTS_GC_SECTIONS FALSE)
if (LD_USAGE MATCHES "--gdb-index")
    set(LD_SUPPORTS_GDB_INDEX TRUE)
endif ()
if (LD_USAGE MATCHES "--disable-new-dtags")
    set(LD_SUPPORTS_DISABLE_NEW_DTAGS TRUE)
endif ()
if (LD_USAGE MATCHES "--gc-sections")
    set(LD_SUPPORTS_GC_SECTIONS TRUE)
endif ()
set(LD_SUPPORTS_ALLOW_MULTIPLE_DEFINITION FALSE)
if (LD_USAGE MATCHES "allow-multiple-definition")
    set(LD_SUPPORTS_ALLOW_MULTIPLE_DEFINITION TRUE)
endif ()
set(LD_SUPPORTS_PACK_RELATIVE_RELOCS FALSE)
if (LD_USAGE MATCHES "pack-relative-relocs" OR LD_USAGE MATCHES "--pack-dyn-relocs=[^ ]*relr")
    set(LD_SUPPORTS_PACK_RELATIVE_RELOCS TRUE)
endif ()
set(LD_SUPPORTS_NODELETE FALSE)
if (LD_USAGE MATCHES "-z nodelete" OR LD_VARIANT STREQUAL LLD)
    set(LD_SUPPORTS_NODELETE TRUE)
endif ()
unset(LD_USAGE)

message(STATUS "Linker variant in use: ${LD_VARIANT} ")
message(STATUS "  Linker supports thin archives - ${LD_SUPPORTS_THIN_ARCHIVES}")
message(STATUS "  Linker supports split debug info - ${LD_SUPPORTS_SPLIT_DEBUG}")
message(STATUS "  Linker supports --gdb-index - ${LD_SUPPORTS_GDB_INDEX}")
message(STATUS "  Linker supports --disable-new-dtags - ${LD_SUPPORTS_DISABLE_NEW_DTAGS}")
message(STATUS "  Linker supports --gc-sections - ${LD_SUPPORTS_GC_SECTIONS}")
message(STATUS "  Linker supports -z pack-relative-relocs - ${LD_SUPPORTS_PACK_RELATIVE_RELOCS}")
message(STATUS "  Linker supports -z nodelete - ${LD_SUPPORTS_NODELETE}")

# Determine whether the archiver in use supports thin archives.
separate_arguments(AR_VERSION_COMMAND UNIX_COMMAND "${CMAKE_AR} -V")
execute_process(
    COMMAND ${AR_VERSION_COMMAND}
    OUTPUT_VARIABLE AR_VERSION
    RESULT_VARIABLE AR_STATUS
    ERROR_QUIET
)
unset(AR_VERSION_COMMAND)

set(AR_SUPPORTS_THIN_ARCHIVES FALSE)
if (AR_STATUS EQUAL 0)
    if (AR_VERSION MATCHES "^GNU ar ")
        set(AR_VARIANT BFD)
        set(AR_SUPPORTS_THIN_ARCHIVES TRUE)
    elseif (AR_VERSION MATCHES "(^|[ \t])LLVM ")
        set(AR_VARIANT LLVM)
        set(AR_SUPPORTS_THIN_ARCHIVES TRUE)
    else ()
        set(AR_VARIANT UNKNOWN)
    endif ()
endif ()
unset(AR_VERSION)
unset(AR_STATUS)
message(STATUS "Archiver variant in use: ${AR_VARIANT}")
message(STATUS "  Archiver supports thin archives - ${AR_SUPPORTS_THIN_ARCHIVES}")

# Remove unused sections to reduce the binary size when supported.
if (LD_SUPPORTS_GC_SECTIONS)
    WEBKIT_APPEND_GLOBAL_COMPILER_FLAGS(-ffunction-sections -fdata-sections)
    add_link_options("LINKER:--gc-sections")
endif ()

# Use --disable-new-dtags to ensure that the rpath set by CMake when building
# will use a DT_RPATH entry in the ELF headers, to ensure that the build
# directory lib/ subdir is always used and developers do not accidentally run
# test programs from the build directory against system libraries. Without
# passing the option DT_RUNPATH is used, which can be overridden by the value
# of LD_LIBRARY_PATH set in the environment, resulting in unexpected behaviour
# for developers.
if (LD_SUPPORTS_DISABLE_NEW_DTAGS)
    add_link_options("LINKER:--disable-new-dtags")
endif ()

option(LD_PACK_RELATIVE_RELOCS "Pack relative relocations using DT_RELR" ${LD_SUPPORTS_PACK_RELATIVE_RELOCS})
if (LD_PACK_RELATIVE_RELOCS)
    add_link_options("LINKER:-z,pack-relative-relocs")
endif ()

# Prefer thin archives by default if they can be both created by the
# archiver and read back by the linker.
if (AR_SUPPORTS_THIN_ARCHIVES AND LD_SUPPORTS_THIN_ARCHIVES)
    set(USE_THIN_ARCHIVES_DEFAULT ON)
else ()
    set(USE_THIN_ARCHIVES_DEFAULT OFF)
endif ()
option(USE_THIN_ARCHIVES "Produce all static libraries as thin archives" ${USE_THIN_ARCHIVES_DEFAULT})

if (USE_THIN_ARCHIVES)
    set(CMAKE_CXX_ARCHIVE_CREATE "<CMAKE_AR> crT <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> crT <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_CXX_ARCHIVE_APPEND "<CMAKE_AR> rT <TARGET> <LINK_FLAGS> <OBJECTS>")
    set(CMAKE_C_ARCHIVE_APPEND "<CMAKE_AR> rT <TARGET> <LINK_FLAGS> <OBJECTS>")
endif ()

set(ENABLE_DEBUG_FISSION_DEFAULT OFF)
if (ENABLE_DEVELOPER_MODE AND (CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo") AND NOT CMAKE_GENERATOR MATCHES "Visual Studio")
    WEBKIT_CHECK_COMPILER_FLAGS(CXX CXX_COMPILER_SUPPORTS_GSPLIT_DWARF -gsplit-dwarf)
    if (CXX_COMPILER_SUPPORTS_GSPLIT_DWARF AND LD_SUPPORTS_SPLIT_DEBUG)
        set(ENABLE_DEBUG_FISSION_DEFAULT ON)
    endif ()
endif ()

option(DEBUG_FISSION "Use Debug Fission support" ${ENABLE_DEBUG_FISSION_DEFAULT})

if (DEBUG_FISSION)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -gsplit-dwarf")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -gsplit-dwarf")
    if (LD_SUPPORTS_GDB_INDEX)
        add_link_options("LINKER:--gdb-index")
    endif ()
endif ()

option(CLANG_TIME_TRACE "Generate Clang time trace profiling output" OFF)
if (CLANG_TIME_TRACE AND COMPILER_IS_CLANG)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -ftime-trace")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -ftime-trace")
    set(CMAKE_OBJC_FLAGS "${CMAKE_OBJC_FLAGS} -ftime-trace")
    set(CMAKE_OBJCXX_FLAGS "${CMAKE_OBJCXX_FLAGS} -ftime-trace")
endif ()

# Where traced builds record Swift compile jobs for Tools/Scripts/swift/order_sources_for_batching.py. It lives
# outside the build directory so that what one build learns survives clean builds.
if (APPLE)
    set(_swift_batch_history_default "$ENV{HOME}/Library/Caches/WebKit/swift-batch-history.json")
elseif (DEFINED ENV{XDG_CACHE_HOME})
    set(_swift_batch_history_default "$ENV{XDG_CACHE_HOME}/WebKit/swift-batch-history.json")
else ()
    set(_swift_batch_history_default "$ENV{HOME}/.cache/WebKit/swift-batch-history.json")
endif ()
set(WEBKIT_SWIFT_BATCH_HISTORY "${_swift_batch_history_default}" CACHE FILEPATH "Per-machine history of Swift compile jobs, used to balance the Swift driver's batches")

option(SWIFT_NINJA_TRACE "Collect ninja and swift driver execution data and produce a Perfetto-style trace" OFF)
if (SWIFT_NINJA_TRACE)
    if (WIN32)
        # Would need to adapt clang-cl argument parsing logic and provide a
        # Windows finalizer script.
        message(FATAL_ERROR "SWIFT_NINJA_TRACE is not supported on Windows")
    endif ()
    # Tracing uses a swiftc harness that captures job info from stdio.
    # --swift-wrapper= is recognized by swiftc-wrapper.py, so we end up
    # with nested, independent harnesses.
    set(SWIFT_JOBS_LOG "${CMAKE_BINARY_DIR}/swift-jobs.jsonl")
    set(SWIFT_STATS_DIR "${CMAKE_BINARY_DIR}/swift-stats")
    set(SWIFT_NINJA_TRACE_FINALIZE "${CMAKE_BINARY_DIR}/swift-trace-finalize.sh")
    add_compile_options($<$<COMPILE_LANGUAGE:Swift>:--swift-wrapper=${CMAKE_SOURCE_DIR}/Tools/Scripts/swift/swiftc_job_recorder.py>)
    add_compile_options($<$<COMPILE_LANGUAGE:Swift>:--jobs-log=${SWIFT_JOBS_LOG}>)
    add_compile_options("$<$<COMPILE_LANGUAGE:Swift>:SHELL:-stats-output-dir ${SWIFT_STATS_DIR}>")

    file(MAKE_DIRECTORY ${SWIFT_STATS_DIR})
    file(GENERATE
        OUTPUT ${SWIFT_NINJA_TRACE_FINALIZE}
        CONTENT "#!/bin/sh -ex
${CMAKE_SOURCE_DIR}/Tools/Scripts/swift/ninja_build_trace.py \
--ninja-log ${CMAKE_BINARY_DIR}/.ninja_log \
--jobs-log ${SWIFT_JOBS_LOG} \
--stats-dir ${SWIFT_STATS_DIR} \"$@\"
${CMAKE_SOURCE_DIR}/Tools/Scripts/swift/order_sources_for_batching.py --ingest-only \
--history \"${WEBKIT_SWIFT_BATCH_HISTORY}\" --source-dir ${CMAKE_SOURCE_DIR} \
--observe-jobs-log ${SWIFT_JOBS_LOG} --observe-stats-dir ${SWIFT_STATS_DIR} \
|| echo \"warning: could not update ${WEBKIT_SWIFT_BATCH_HISTORY}\" >&2"
        FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
    )
    # Defer to print this instructional message at the end of configuration.
cmake_language(DEFER CALL message NOTICE "\
============================
Swift+Ninja tracing enabled!
============================
Perform a clean build (cmake --build ... --clean-first). Then finalize the
trace by running:

    ${SWIFT_NINJA_TRACE_FINALIZE} -o trace.json

and load the result into <https://ui.perfetto.dev>.
")
endif ()

set(GCC_OFFLINEASM_SOURCE_MAP_DEFAULT OFF)
if (CMAKE_BUILD_TYPE STREQUAL "Debug" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    set(GCC_OFFLINEASM_SOURCE_MAP_DEFAULT ON)
endif ()

option(GCC_OFFLINEASM_SOURCE_MAP
  "Produce debug line information for offlineasm-generated code"
  ${GCC_OFFLINEASM_SOURCE_MAP_DEFAULT})

# Enable the usage of OpenMP.
#  - At this moment, OpenMP is only used as an alternative implementation
#    to native threads for the parallelization of the SVG filters.
#
# FIXME: there is no option() for this, so how can it ever be enabled...?
if (USE_OPENMP)
    find_package(OpenMP REQUIRED)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${OpenMP_C_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${OpenMP_CXX_FLAGS}")
endif ()

# Detect the kind of C++ standard library being used, to enable assertions.
set(CXX_STDLIB_VARIANT "UNKNOWN")
set(CXX_STDLIB_ASSERTIONS_MACRO)
set(CXX_STDLIB_TEST_SOURCE "
    #if defined(__clang__)
    #include <utility>
    int main() { return _LIBCPP_VERSION; }
    #else
    #error Clang needed for libc++
    #endif
")
if (APPLE)
    set(CXX_STDLIB_VARIANT "LIBCPP 19+")
    set(CXX_STDLIB_ASSERTIONS_MACRO _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE)
else ()
    check_cxx_source_compiles("${CXX_STDLIB_TEST_SOURCE}" CXX_STDLIB_IS_LIBCPP)
    if (CXX_STDLIB_IS_LIBCPP)
        set(CXX_STDLIB_TEST_SOURCE "
            #include <utility>
            #if _LIBCPP_VERSION >= 190000
            int main() { }
            #else
            #error libc++ is older than 19.x
            #endif
        ")
        check_cxx_source_compiles("${CXX_STDLIB_TEST_SOURCE}" CXX_STDLIB_IS_LIBCPP_19_OR_NEWER)
        if (CXX_STDLIB_IS_LIBCPP_19_OR_NEWER)
            set(CXX_STDLIB_VARIANT "LIBCPP 19+")
            set(CXX_STDLIB_ASSERTIONS_MACRO _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE)
        else ()
            set(CXX_STDLIB_VARIANT "LIBCPP <19")
            set(CXX_STDLIB_ASSERTIONS_MACRO _LIBCPP_ENABLE_ASSERTIONS=1)
        endif ()
    else ()
        set(CXX_STDLIB_TEST_SOURCE "
        #include <utility>
        int main() { return _GLIBCXX_RELEASE; }
        ")
        check_cxx_source_compiles("${CXX_STDLIB_TEST_SOURCE}" CXX_STDLIB_IS_GLIBCXX)
        if (CXX_STDLIB_IS_GLIBCXX)
            set(CXX_STDLIB_VARIANT "GLIBCXX")
            set(CXX_STDLIB_ASSERTIONS_MACRO _GLIBCXX_ASSERTIONS=1)
        endif ()
    endif ()
endif ()
message(STATUS "C++ standard library in use: ${CXX_STDLIB_VARIANT}")

if (CXX_STDLIB_ASSERTIONS_MACRO)
    set(USE_CXX_STDLIB_ASSERTIONS_DEFAULT ON)
else ()
    set(USE_CXX_STDLIB_ASSERTIONS_DEFAULT OFF)
endif ()
option(USE_CXX_STDLIB_ASSERTIONS
    "Enable lightweight run-time assertions in the C++ standard library"
    ${USE_CXX_STDLIB_ASSERTIONS_DEFAULT})

if (USE_CXX_STDLIB_ASSERTIONS)
    if (CXX_STDLIB_ASSERTIONS_MACRO)
        message(STATUS "  Assertions enabled, ${CXX_STDLIB_ASSERTIONS_MACRO}")
        webkit_add_compile_definitions("${CXX_STDLIB_ASSERTIONS_MACRO}")
    else ()
        message(STATUS "  Assertions disabled, CXX_STDLIB_ASSERTIONS_MACRO undefined")
    endif ()
else ()
    message(STATUS "  Assertions disabled, USE_CXX_STDLIB_ASSERTIONS=${USE_CXX_STDLIB_ASSERTIONS}")
endif ()

# GTK and WPE use the GNU installation directories as defaults.
if (NOT PORT STREQUAL "GTK" AND NOT PORT STREQUAL "WPE")
    set(LIB_INSTALL_DIR "${CMAKE_INSTALL_PREFIX}/lib" CACHE PATH "Absolute path to library installation directory")
    set(EXEC_INSTALL_DIR "${CMAKE_INSTALL_PREFIX}/bin" CACHE PATH "Absolute path to executable installation directory")
    set(LIBEXEC_INSTALL_DIR "${CMAKE_INSTALL_PREFIX}/bin" CACHE PATH "Absolute path to install executables executed by the library")
endif ()

set(ENABLE_ASSERTS "AUTO" CACHE STRING "Enable or disable assertions regardless of build type")
set_property(CACHE ENABLE_ASSERTS PROPERTY STRINGS "AUTO" "ON" "OFF")

if (ENABLE_ASSERTS STREQUAL "AUTO")
    # The default value is handled by the NDEBUG define which is generally set by the toolchain module used by CMake.
elseif (ENABLE_ASSERTS)
    WEBKIT_PREPEND_GLOBAL_COMPILER_FLAGS(-DASSERT_ENABLED=1)
elseif (NOT ENABLE_ASSERTS)
    WEBKIT_PREPEND_GLOBAL_COMPILER_FLAGS(-DASSERT_ENABLED=0)
endif ()

if (NOT APPLE)
    # Check whether features.h header exists.
    # Including glibc's one defines __GLIBC__, that is used in Platform.h
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_FEATURES_H features.h)

    # Check for headers
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_ERRNO_H errno.h)
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_LANGINFO_H langinfo.h)
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_MMAP sys/mman.h)
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_PTHREAD_NP_H pthread_np.h)
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_SYS_PARAM_H sys/param.h)
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_SYS_TIME_H sys/time.h)
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_SYS_TIMEB_H sys/timeb.h)
    WEBKIT_CHECK_HAVE_INCLUDE(HAVE_LINUX_MEMFD_H linux/memfd.h)

    # Check for functions
    # _GNU_SOURCE=1 is required to expose statx
    list(APPEND CMAKE_REQUIRED_DEFINITIONS "-D_GNU_SOURCE=1")
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_ALIGNED_MALLOC _aligned_malloc malloc.h)
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_LOCALTIME_R localtime_r time.h)
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_MALLOC_TRIM malloc_trim malloc.h)
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_MKOSTEMPS mkostemps stdlib.h)
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_STATX statx sys/stat.h)
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_TIMEGM timegm time.h)
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_TIMERFD timerfd_create sys/timerfd.h)
    WEBKIT_CHECK_HAVE_FUNCTION(HAVE_VASPRINTF vasprintf stdio.h)

    # Check for symbols
    WEBKIT_CHECK_HAVE_SYMBOL(HAVE_REGEX_H regexec regex.h)
    if (NOT (${CMAKE_SYSTEM_NAME} STREQUAL "Darwin"))
        WEBKIT_CHECK_HAVE_SYMBOL(HAVE_PTHREAD_MAIN_NP pthread_main_np pthread_np.h)
    endif ()
    WEBKIT_CHECK_HAVE_SYMBOL(HAVE_MAP_ALIGNED MAP_ALIGNED sys/mman.h)
    WEBKIT_CHECK_HAVE_SYMBOL(HAVE_SHM_ANON SHM_ANON sys/mman.h)
    WEBKIT_CHECK_HAVE_SYMBOL(HAVE_TIMINGSAFE_BCMP timingsafe_bcmp string.h)
    # Windows has signal.h but is missing symbols that are used in calls to signal.
    WEBKIT_CHECK_HAVE_SYMBOL(HAVE_SIGNAL_H SIGTRAP signal.h)

    # Check for struct members
    WEBKIT_CHECK_HAVE_STRUCT(HAVE_STAT_BIRTHTIME "struct stat" st_birthtime sys/stat.h)
    WEBKIT_CHECK_HAVE_STRUCT(HAVE_TM_GMTOFF "struct tm" tm_gmtoff time.h)
    WEBKIT_CHECK_HAVE_STRUCT(HAVE_TM_ZONE "struct tm" tm_zone time.h)

    # Check for int types
    # Some standard libraries (e.g. the Microsoft STL) do not support __int128_t.
    set(INT128_TEST_SOURCE "
        #include <limits>
        #include <utility>
        static_assert(std::numeric_limits<__int128_t>::is_specialized);
        static_assert(std::numeric_limits<__int128_t>::is_signed);
        static_assert(std::numeric_limits<__uint128_t>::is_specialized);
        static_assert(alignof(std::pair<long long, __int128_t>) == alignof(__int128_t));
        int main() { return 0; }
    ")
    check_cxx_source_compiles("${INT128_TEST_SOURCE}" INT128_IS_USABLE)

    if (INT128_IS_USABLE)
      SET_AND_EXPOSE_TO_BUILD(HAVE_INT128_T TRUE)
    endif ()

    # Check which filesystem implementation is available if any
    if (STD_FILESYSTEM_IS_AVAILABLE)
        SET_AND_EXPOSE_TO_BUILD(HAVE_STD_FILESYSTEM TRUE)
    elseif (STD_EXPERIMENTAL_FILESYSTEM_IS_AVAILABLE)
        SET_AND_EXPOSE_TO_BUILD(HAVE_STD_EXPERIMENTAL_FILESYSTEM TRUE)
    endif ()
endif ()
