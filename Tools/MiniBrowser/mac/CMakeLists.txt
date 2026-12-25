set(MINIBROWSER_DIR "${TOOLS_DIR}/MiniBrowser/mac")

find_library(SECURITYINTERFACE_LIBRARY SecurityInterface)

set(PRODUCT_BUNDLE_IDENTIFIER "org.webkit.MiniBrowser")

set(MiniBrowser_SOURCES
    ${MINIBROWSER_DIR}/AppDelegate.m
    ${MINIBROWSER_DIR}/AutomationConnection.m
    ${MINIBROWSER_DIR}/BrowserWindowController.m
    ${MINIBROWSER_DIR}/ExtensionManagerWindowController.m
    ${MINIBROWSER_DIR}/HistoryButton.swift
    ${MINIBROWSER_DIR}/MBToolbarItem.swift
    ${MINIBROWSER_DIR}/SettingsController.m
    ${MINIBROWSER_DIR}/WK1BrowserWindowController.m
    ${MINIBROWSER_DIR}/WK2BrowserWindowController.m
    ${MINIBROWSER_DIR}/WebProcessAggregator.swift
    ${MINIBROWSER_DIR}/WebProcessListWindowController.swift
    ${MINIBROWSER_DIR}/main.swift
)

set(MiniBrowser_INCLUDE_DIRECTORIES
    ${WTF_FRAMEWORK_HEADERS_DIR}
    ${CMAKE_SOURCE_DIR}/Source
    ${MINIBROWSER_DIR}
)
if (NOT USE_FRAMEWORK_BUNDLES)
    list(APPEND MiniBrowser_INCLUDE_DIRECTORIES
        ${WebKit_FRAMEWORK_HEADERS_DIR}
        ${WebKitLegacy_FRAMEWORK_HEADERS_DIR}
        ${WebCore_PRIVATE_FRAMEWORK_HEADERS_DIR}
        ${JavaScriptCore_FRAMEWORK_HEADERS_DIR}
        ${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS_DIR}
    )
endif ()

set(MiniBrowser_LIBRARIES
    ${SECURITYINTERFACE_LIBRARY}
    "-framework Cocoa"
    "-framework PDFKit"
    "-framework QuartzCore"
    "-framework UniformTypeIdentifiers"
    "-framework UserNotifications"
    WebKit::WebKit
    WebKit::WebKitLegacy
)

set(EXECUTABLE_NAME MiniBrowser)
set(PRODUCT_NAME MiniBrowser)

set(MiniBrowser_Contents_Directory ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/MiniBrowser.app/Contents)
file(MAKE_DIRECTORY ${MiniBrowser_Contents_Directory}/Resources)
set(MiniBrowser_XIBS
    ${MINIBROWSER_DIR}/BrowserWindow.xib
    ${MINIBROWSER_DIR}/ExtensionManagerWindowController.xib
    ${MINIBROWSER_DIR}/MainMenu.xib
)
# FIXME: Compile the nibs for CMAKE_OSX_DEPLOYMENT_TARGET, with --minimum-deployment-target.
# FIXME: Run ibtool from the configured Xcode, with WEBKIT_XCRUN.
# FIXME: Have ibtool print its errors and warnings as text, with --errors --warnings --output-format human-readable-text.
foreach (_xib IN LISTS MiniBrowser_XIBS)
    get_filename_component(_nib_name ${_xib} NAME_WE)
    set(_nib ${MiniBrowser_Contents_Directory}/Resources/${_nib_name}.nib)
    add_custom_command(OUTPUT ${_nib}
        COMMAND ibtool --compile ${_nib} ${_xib}
        DEPENDS ${_xib}
        VERBATIM)
    list(APPEND MiniBrowser_NIBS ${_nib})
endforeach ()
add_custom_target(MiniBrowserNibs ALL DEPENDS ${MiniBrowser_NIBS})

include_directories(${MiniBrowser_INCLUDE_DIRECTORIES})
# FIXME: Use the standard WEBKIT_EXECUTABLE macro.
add_executable(MiniBrowser MACOSX_BUNDLE ${MiniBrowser_SOURCES})
# FIXME: This should not need WEBCORE_EXPORT defined.  This means we are including WebCore headers, and we should not.
WEBKIT_SCOPE_OPTIONS_TO_NON_SWIFT(_minibrowser_objc_options -fobjc-arc -include ${MINIBROWSER_DIR}/MiniBrowser_Prefix.pch -DWEBCORE_EXPORT=)
target_compile_options(MiniBrowser PRIVATE ${_minibrowser_objc_options})
unset(_minibrowser_objc_options)
# FIXME: Remove once source files are fixed. https://bugs.webkit.org/show_bug.cgi?id=312034
WEBKIT_ADD_TARGET_CXX_FLAGS(MiniBrowser -Wno-unused-parameter)
set_target_properties(MiniBrowser PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST ${MINIBROWSER_DIR}/Info.plist
    Swift_MODULE_NAME MiniBrowser
)

# The SPI include paths resolve the modules WebKit's Swift interface imports, as
# SWIFT_INCLUDE_PATHS does in Configurations/Base.xcconfig.
webkit_target_add_swift_options(MiniBrowser
    -F${CMAKE_LIBRARY_OUTPUT_DIRECTORY}
    "-I${WEBKIT_DIR}/Platform/spi/Cocoa"
    "-I${WEBKIT_DIR}/Platform/spi/Cocoa/Modules"
    "-import-objc-header ${TOOLS_DIR}/MiniBrowser/MiniBrowser-Bridging-Header.h"
)
get_target_property(_webkit_binary_dir WebKit BINARY_DIR)
webkit_target_add_swift_objc_importer_options(MiniBrowser "${_webkit_binary_dir}/WebKit.platform-swift-args.resp")
unset(_webkit_binary_dir)
target_link_libraries(MiniBrowser ${MiniBrowser_LIBRARIES})
add_dependencies(MiniBrowser MiniBrowserNibs)
set(MiniBrowser_XPC_SERVICES WebProcess NetworkProcess GPUProcess)
if (TARGET WebProcessEnhancedSecurity)
    list(APPEND MiniBrowser_XPC_SERVICES WebProcessEnhancedSecurity WebProcessCaptivePortal)
endif ()
foreach (_service IN LISTS MiniBrowser_XPC_SERVICES)
    set_property(TARGET MiniBrowser APPEND PROPERTY LINK_DEPENDS $<TARGET_FILE:${_service}>)
endforeach ()

if (USE_APPLE_INTERNAL_SDK)
    set_property(TARGET MiniBrowser PROPERTY CODE_SIGN_ENTITLEMENTS
        ${MINIBROWSER_DIR}/../MiniBrowser-internal.entitlements)
else ()
    set_property(TARGET MiniBrowser PROPERTY CODE_SIGN_ENTITLEMENTS
        ${MINIBROWSER_DIR}/../MiniBrowser.entitlements)
endif ()
_WEBKIT_ADD_DSYM(MiniBrowser)
# The bundle's signature covers its Info.plist and resources.
_WEBKIT_ADD_CODE_SIGN(MiniBrowser DEPENDS ${MiniBrowser_Contents_Directory}/Info.plist ${MiniBrowser_NIBS})

# SIP strips DYLD_* for XPC children, so they load system WebKit -> version mismatch crash.
# Set __XPC_DYLD_FRAMEWORK_PATH so XPC services find this build's frameworks.
# Mirrors Tools/Scripts/webkitdirs.pm:setupMacWebKitEnvironment().
file(WRITE ${CMAKE_BINARY_DIR}/run-minibrowser
"#!/bin/bash
DIR=\"\$(cd \"\$(dirname \"\${BASH_SOURCE[0]}\")\" && pwd)\"
export DYLD_FRAMEWORK_PATH=\"\$DIR\${DYLD_FRAMEWORK_PATH:+:\$DYLD_FRAMEWORK_PATH}\"
export __XPC_DYLD_FRAMEWORK_PATH=\"\$DIR\"
export DYLD_LIBRARY_PATH=\"\$DIR\${DYLD_LIBRARY_PATH:+:\$DYLD_LIBRARY_PATH}\"
export __XPC_DYLD_LIBRARY_PATH=\"\$DIR\"
exec \"\$DIR/MiniBrowser.app/Contents/MacOS/MiniBrowser\" \"\$@\"
")
file(CHMOD ${CMAKE_BINARY_DIR}/run-minibrowser PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
