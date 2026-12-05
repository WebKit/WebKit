list(APPEND bmalloc_PUBLIC_HEADERS
    Configurations/module.modulemap
)

# Normally we don't want to re-export this API.
# We do need it for getting debug info for the whole process.
if (NOT ENABLE_JAVASCRIPTCORE_TOOLS_HEAP)
    list(APPEND bmalloc_PRIVATE_DEFINITIONS PAS_BMALLOC_HIDDEN=1)
endif ()

list(APPEND bmalloc_SOURCES
    bmalloc/ProcessCheck.mm
)

find_library(FOUNDATION_LIBRARY Foundation)
list(APPEND bmalloc_LIBRARIES ${FOUNDATION_LIBRARY})

target_compile_options(bmalloc PRIVATE -fno-threadsafe-statics)
