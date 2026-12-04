# FIXME: re-enable for WPE/GTK once forwarded headers land. https://bugs.webkit.org/show_bug.cgi?id=180063
if (COMPILER_IS_CLANG AND NOT COMPILER_IS_CLANG_CL AND NOT PORT STREQUAL "WPE" AND NOT PORT STREQUAL "GTK")
    set(_USE_HEADER_MAPS_DEFAULT ON)
else ()
    set(_USE_HEADER_MAPS_DEFAULT OFF)
endif ()
option(USE_HEADER_MAPS "Collapse per-target include directories into a Clang header map" ${_USE_HEADER_MAPS_DEFAULT})

function(WEBKIT_ADD_HEADER_MAP target)
    set(options QUOTED BRACKETED)
    set(oneValueArgs DESTINATION)
    set(multiValueArgs FILES)
    cmake_parse_arguments(opt "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    string(REPLACE ";" "\n" body "${opt_FILES}")

    get_property(written GLOBAL PROPERTY _WEBKIT_HEADER_MAPS_WRITTEN)
    if (written)
        message(FATAL_ERROR "Header map \"${opt_DESTINATION}\" is requested after WEBKIT_WRITE_HEADER_MAPS")
    endif ()
    get_property(jobs GLOBAL PROPERTY _WEBKIT_PENDING_HEADER_MAPS)
    string(FIND "\n${jobs}" "\n${opt_DESTINATION}\t" queued)
    if (NOT queued EQUAL -1)
        message(FATAL_ERROR "Header map \"${opt_DESTINATION}\" is requested twice")
    endif ()

    # Only regenerate headermaps if the manifest file has changed. Bump the
    # version number in the path when this function or write-header-maps.py
    # changes and needs to invalidate existing listings.
    set(manifest "${opt_DESTINATION}.v1.txt")
    if (EXISTS ${manifest} AND EXISTS ${opt_DESTINATION})
        file(READ ${manifest} old_body)
        if ("${old_body}" STREQUAL "${body}")
            return ()
        endif ()
    endif ()
    if (NOT opt_QUOTED AND NOT opt_BRACKETED)
        message(AUTHOR_WARNING "Must call with QUOTED and/or BRACKETED argument")
        return ()
    elseif (opt_QUOTED AND opt_BRACKETED)
        set(mode BOTH)
    elseif (opt_QUOTED)
        set(mode QUOTED)
    else ()
        set(mode BRACKETED)
    endif ()

    file(WRITE ${manifest}.new ${body})
    set_property(GLOBAL APPEND_STRING PROPERTY _WEBKIT_PENDING_HEADER_MAPS
        "${opt_DESTINATION}\t${target}\t${CMAKE_CURRENT_SOURCE_DIR}\t${mode}\n")
endfunction()

function(WEBKIT_WRITE_HEADER_MAPS)
    set_property(GLOBAL PROPERTY _WEBKIT_HEADER_MAPS_WRITTEN ON)
    get_property(jobs GLOBAL PROPERTY _WEBKIT_PENDING_HEADER_MAPS)
    if (NOT jobs)
        return ()
    endif ()
    set(jobs_file ${CMAKE_BINARY_DIR}/CMakeFiles/WebKitHeaderMaps.txt)
    file(WRITE ${jobs_file} "${jobs}")
    execute_process(
        COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/write-header-maps.py ${TOOLS_DIR}/Scripts/hmaptool ${jobs_file}
        RESULT_VARIABLE result
    )
    if (NOT result EQUAL 0)
        message(FATAL_ERROR "Generating the header maps in ${jobs_file} failed")
    endif ()
endfunction()
