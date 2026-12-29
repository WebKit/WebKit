list(APPEND bmalloc_PUBLIC_HEADERS
    Configurations/module.modulemap
)

# Lets Clang find the bmalloc_Private module by name; see the comment in that file.
file(MAKE_DIRECTORY ${bmalloc_FRAMEWORK_HEADERS_DIR}/bmalloc_Private)
WEBKIT_COPY_FILES(bmalloc_CopyPrivateModuleMap
    DESTINATION ${bmalloc_FRAMEWORK_HEADERS_DIR}/bmalloc_Private
    FILES Configurations/bmalloc_Private/module.modulemap
    FLATTENED
)
list(APPEND bmalloc_INTERFACE_DEPENDENCIES bmalloc_CopyPrivateModuleMap)

list(APPEND bmalloc_PRIVATE_DEFINITIONS PAS_BMALLOC_HIDDEN=1)

list(APPEND bmalloc_SOURCES
    bmalloc/ProcessCheck.mm
)

find_library(FOUNDATION_LIBRARY Foundation)
list(APPEND bmalloc_LIBRARIES ${FOUNDATION_LIBRARY})

target_compile_options(bmalloc PRIVATE -fno-threadsafe-statics)
