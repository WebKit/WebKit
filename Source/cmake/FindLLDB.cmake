# - Try to find LLDB's C++ SB API.
# Once done, this will define
#
#  LLDB_FOUND - LLDB's SB API was found
#  LLDB_VERSION - the version of that LLDB
#  LLDB_INCLUDE_DIRS - the LLDB include directories
#  LLDB_LIBRARIES - link these to use LLDB.
#  LLDB::LLDB - an imported target
#
# Copyright (C) 2026 Igalia S.L.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#     notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#     notice, this list of conditions and the following disclaimer in the
#     documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDER AND ITS CONTRIBUTORS ``AS
# IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
# THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
# PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR ITS
# CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
# EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
# PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
# OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
# WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
# OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
# ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

set(LLDB_PREFIXES ${LLDB_ROOT} $ENV{LLDB_ROOT})
if (APPLE)
    # Where the LLVM release tarball is expected to be unpacked.
    list(APPEND LLDB_PREFIXES "$ENV{HOME}/Library/Developer/LLVM-21.1.8-macOS-ARM64")
else ()
    # apt's liblldb-<version>-dev, newest first.
    foreach (_version RANGE 30 21 -1)
        list(APPEND LLDB_PREFIXES "/usr/lib/llvm-${_version}")
    endforeach ()
endif ()

find_path(LLDB_INCLUDE_DIR
    NAMES lldb/API/LLDB.h
    PATHS ${LLDB_PREFIXES}
    PATH_SUFFIXES include
)

if (LLDB_INCLUDE_DIR)
    # The library must come from the headers' own install, or a machine with
    # several LLVMs could link one against another's headers.
    get_filename_component(LLDB_PREFIX "${LLDB_INCLUDE_DIR}" DIRECTORY)
    find_library(LLDB_LIBRARY
        NAMES lldb
        HINTS "${LLDB_PREFIX}"
        PATH_SUFFIXES lib lib64
        NO_DEFAULT_PATH
    )
endif ()

if (LLDB_LIBRARY)
    file(REAL_PATH "${LLDB_LIBRARY}" _LLDB_REAL_LIBRARY)
    file(REAL_PATH "${LLDB_INCLUDE_DIR}" _LLDB_REAL_INCLUDE_DIR)
    get_filename_component(_LLDB_LIBRARY_NAME "${_LLDB_REAL_LIBRARY}" NAME)
    if (_LLDB_LIBRARY_NAME MATCHES "lldb[-.]([0-9]+(\\.[0-9]+)*)")
        set(LLDB_VERSION "${CMAKE_MATCH_1}")
    elseif (_LLDB_REAL_INCLUDE_DIR MATCHES "llvm[-/]([0-9]+(\\.[0-9]+)*)")
        set(LLDB_VERSION "${CMAKE_MATCH_1}")
    endif ()
endif ()

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(LLDB
    REQUIRED_VARS LLDB_INCLUDE_DIR LLDB_LIBRARY
    VERSION_VAR LLDB_VERSION
)

mark_as_advanced(
    LLDB_INCLUDE_DIR
    LLDB_LIBRARY
)

if (LLDB_FOUND)
    set(LLDB_LIBRARIES ${LLDB_LIBRARY})
    set(LLDB_INCLUDE_DIRS ${LLDB_INCLUDE_DIR})

    if (NOT TARGET LLDB::LLDB)
        # CMake gives an imported target's include directories to its users as
        # -isystem, which keeps warnings in LLDB's headers out of WebKit's -Werror.
        add_library(LLDB::LLDB INTERFACE IMPORTED GLOBAL)
        set_target_properties(LLDB::LLDB PROPERTIES
            INTERFACE_LINK_LIBRARIES "${LLDB_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${LLDB_INCLUDE_DIR}"
        )
    endif ()
endif ()
