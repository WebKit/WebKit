# Processes an Info.plist at configure time, the way Xcode's ProcessInfoPlistFile
# build step does.
#
# usage: WEBKIT_PROCESS_INFO_PLIST(<input> <output>
#   [PREPROCESS]                                # run <input> through the C preprocessor first
#   [PREPROCESSOR_DEFINITIONS <definition>...]  # NAME or NAME=VALUE macros to define while preprocessing
#   [TARGETED_DEVICE_FAMILY <family>...]        # UIDeviceFamily values, narrowed to the SDK; defaults to the SDK's primary family (iPad and Mac for MacCatalyst)
#   [REQUIRED_DEVICE_CAPABILITIES <capability>...] # added to UIRequiredDeviceCapabilities (iOS family)
#   [APP_ICON <name>]                           # the asset catalog's app icon set, for the icon keys actool's partial Info.plist has
#   [TARGET <target>]                           # the framework whose MACOSX_FRAMEWORK_INFO_PLIST becomes <output>
# )
#
# ${VAR} and @VAR@ references are substituted from the calling scope, as
# configure_file() does, and so are $(VAR) references, as Xcode spells them.
# Then it adds common platform keys set by WebKitXcodeSDK, and for Mac Catalyst
# leaves out the iOS-only keys, as Xcode does. actool only writes its partial
# Info.plist at build time, too late for this, so APP_ICON adds the same icon
# keys here.
#
# <output> is only rewritten when its contents change, so reconfiguring doesn't
# relink or re-sign the bundle it belongs to. It's written by
# WEBKIT_WRITE_INFO_PLISTS which CMakeLists.txt calls after adding every target.

function(WEBKIT_PROCESS_INFO_PLIST _input _output)
    cmake_parse_arguments(_arg "PREPROCESS" "APP_ICON;TARGET" "PREPROCESSOR_DEFINITIONS;REQUIRED_DEVICE_CAPABILITIES;TARGETED_DEVICE_FAMILY" ${ARGN})
    if (_arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "WEBKIT_PROCESS_INFO_PLIST: unexpected arguments: ${_arg_UNPARSED_ARGUMENTS}")
    endif ()

    get_filename_component(_input ${_input} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
    get_filename_component(_output ${_output} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_BINARY_DIR})

    get_property(_written GLOBAL PROPERTY _WEBKIT_INFO_PLISTS_WRITTEN)
    if (_written)
        message(FATAL_ERROR "Info.plist \"${_output}\" is requested after WEBKIT_WRITE_INFO_PLISTS")
    endif ()

    set(_script ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/process-info-plist)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_input} ${_script})

    file(READ ${_input} _contents)
    string(REGEX REPLACE "\\$\\(([A-Za-z_]+)\\)" "\${\\1}" _contents "${_contents}")
    string(CONFIGURE "${_contents}" _contents)
    get_filename_component(_name ${_output} NAME)
    string(MD5 _hash ${_output})
    set(_configured ${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/WebKitInfoPlist/${_hash}-${_name})
    file(WRITE ${_configured} "${_contents}")

    set(_options "")
    if (_arg_PREPROCESS)
        list(TRANSFORM _arg_PREPROCESSOR_DEFINITIONS PREPEND -D)
        list(APPEND _options --cpp ${CMAKE_C_COMPILER} ${_arg_PREPROCESSOR_DEFINITIONS})
    endif ()
    if (WEBKIT_SDK_IS_IOS_FAMILY)
        WEBKIT_GET_DEVICE_FAMILY(_device_family ${_arg_TARGETED_DEVICE_FAMILY})
        list(APPEND _options --device-family ${_device_family})
    endif ()
    if (_arg_REQUIRED_DEVICE_CAPABILITIES)
        list(APPEND _options --required-device-capabilities ${_arg_REQUIRED_DEVICE_CAPABILITIES})
    endif ()
    if (_arg_APP_ICON)
        list(APPEND _options --app-icon ${_arg_APP_ICON})
    endif ()
    set(_job ${_configured} ${_output}
        --platform ${WEBKIT_PLATFORM_NAME}
        --sdk ${WEBKIT_SDK_NAME}
        --deployment-target ${CMAKE_OSX_DEPLOYMENT_TARGET}
        ${_options})
    list(JOIN _job "\t" _job)
    set_property(GLOBAL APPEND_STRING PROPERTY _WEBKIT_PENDING_INFO_PLISTS "${_job}\n")
    if (_arg_TARGET)
        set_target_properties(${_arg_TARGET} PROPERTIES MACOSX_FRAMEWORK_INFO_PLIST ${_output})
    endif ()
endfunction()

function(WEBKIT_WRITE_INFO_PLISTS)
    set_property(GLOBAL PROPERTY _WEBKIT_INFO_PLISTS_WRITTEN ON)
    get_property(_jobs GLOBAL PROPERTY _WEBKIT_PENDING_INFO_PLISTS)
    if (NOT _jobs)
        return ()
    endif ()
    set(_jobs_file ${CMAKE_BINARY_DIR}/CMakeFiles/WebKitInfoPlists.txt)
    if (EXISTS ${_jobs_file})
        file(READ ${_jobs_file} _old_jobs)
    endif ()
    if (NOT "${_old_jobs}" STREQUAL "${_jobs}")
        file(WRITE ${_jobs_file} "${_jobs}")
    endif ()
    execute_process(
        COMMAND ${Python_EXECUTABLE} ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/process-info-plist ${_jobs_file}
        COMMAND_ERROR_IS_FATAL ANY)
endfunction()
