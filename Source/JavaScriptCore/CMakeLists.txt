set_property(DIRECTORY . PROPERTY FOLDER "JavaScriptCore")

list(APPEND JavaScriptCore_UNIFIED_SOURCE_LIST_FILES
    "Sources.txt"
)

if (NOT USE_FRAMEWORK_BUNDLES)
    set(JavaScriptCore_INCLUDE_DIRECTORIES
        "${JavaScriptCore_FRAMEWORK_HEADERS_DIR}"
        "${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS_DIR}"
    )
endif ()

set(JavaScriptCore_PRIVATE_INCLUDE_DIRECTORIES
    "${CMAKE_BINARY_DIR}"
    "${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS_DIR}/JavaScriptCore"
    "${JAVASCRIPTCORE_DIR}"
    "${JAVASCRIPTCORE_DIR}/API"
    "${JAVASCRIPTCORE_DIR}/assembler"
    "${JAVASCRIPTCORE_DIR}/b3"
    "${JAVASCRIPTCORE_DIR}/b3/air"
    "${JAVASCRIPTCORE_DIR}/bindings"
    "${JAVASCRIPTCORE_DIR}/builtins"
    "${JAVASCRIPTCORE_DIR}/bytecode"
    "${JAVASCRIPTCORE_DIR}/bytecompiler"
    "${JAVASCRIPTCORE_DIR}/dfg"
    "${JAVASCRIPTCORE_DIR}/disassembler"
    "${JAVASCRIPTCORE_DIR}/disassembler/ARM64"
    "${JAVASCRIPTCORE_DIR}/disassembler/zydis"
    "${JAVASCRIPTCORE_DIR}/domjit"
    "${JAVASCRIPTCORE_DIR}/ftl"
    "${JAVASCRIPTCORE_DIR}/fuzzilli"
    "${JAVASCRIPTCORE_DIR}/heap"
    "${JAVASCRIPTCORE_DIR}/debugger"
    "${JAVASCRIPTCORE_DIR}/inspector"
    "${JAVASCRIPTCORE_DIR}/inspector/agents"
    "${JAVASCRIPTCORE_DIR}/inspector/augmentable"
    "${JAVASCRIPTCORE_DIR}/inspector/remote"
    "${JAVASCRIPTCORE_DIR}/interpreter"
    "${JAVASCRIPTCORE_DIR}/jit"
    "${JAVASCRIPTCORE_DIR}/llint"
    "${JAVASCRIPTCORE_DIR}/lol"
    "${JAVASCRIPTCORE_DIR}/parser"
    "${JAVASCRIPTCORE_DIR}/profiler"
    "${JAVASCRIPTCORE_DIR}/runtime"
    "${JAVASCRIPTCORE_DIR}/runtime/temporal/core"
    "${JAVASCRIPTCORE_DIR}/tools"
    "${JAVASCRIPTCORE_DIR}/wasm"
    "${JAVASCRIPTCORE_DIR}/wasm/debugger"
    "${JAVASCRIPTCORE_DIR}/wasm/js"
    "${JAVASCRIPTCORE_DIR}/yarr"
    "${JavaScriptCore_DERIVED_SOURCES_DIR}"
    "${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector"
    "${JavaScriptCore_DERIVED_SOURCES_DIR}/runtime"
    "${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr"
)

if (USE_CAPSTONE)
    list(APPEND JavaScriptCore_PRIVATE_INCLUDE_DIRECTORIES "${THIRDPARTY_DIR}/capstone/Source/include")
endif ()

set(JavaScriptCore_OBJECT_LUT_SOURCES
    runtime/ArrayConstructor.cpp
    runtime/ArrayPrototype.cpp
    runtime/AsyncFromSyncIteratorPrototype.cpp
    runtime/AsyncGeneratorPrototype.cpp
    runtime/AtomicsObject.cpp
    runtime/BigIntConstructor.cpp
    runtime/BigIntPrototype.cpp
    runtime/BooleanPrototype.cpp
    runtime/ConsoleObject.cpp
    runtime/DateConstructor.cpp
    runtime/DatePrototype.cpp
    runtime/ErrorConstructor.cpp
    runtime/ErrorPrototype.cpp
    runtime/FinalizationRegistryPrototype.cpp
    runtime/FunctionPrototype.cpp
    runtime/GeneratorPrototype.cpp
    runtime/IntlCollatorConstructor.cpp
    runtime/IntlCollatorPrototype.cpp
    runtime/IntlDateTimeFormatConstructor.cpp
    runtime/IntlDateTimeFormatPrototype.cpp
    runtime/IntlDisplayNamesConstructor.cpp
    runtime/IntlDisplayNamesPrototype.cpp
    runtime/IntlDurationFormatConstructor.cpp
    runtime/IntlDurationFormatPrototype.cpp
    runtime/IntlListFormatConstructor.cpp
    runtime/IntlListFormatPrototype.cpp
    runtime/IntlLocalePrototype.cpp
    runtime/IntlNumberFormatConstructor.cpp
    runtime/IntlNumberFormatPrototype.cpp
    runtime/IntlObject.cpp
    runtime/IntlPluralRulesConstructor.cpp
    runtime/IntlPluralRulesPrototype.cpp
    runtime/IntlRelativeTimeFormatConstructor.cpp
    runtime/IntlRelativeTimeFormatPrototype.cpp
    runtime/IntlSegmentIteratorPrototype.cpp
    runtime/IntlSegmenterConstructor.cpp
    runtime/IntlSegmenterPrototype.cpp
    runtime/IntlSegmentsPrototype.cpp
    runtime/JSDataViewPrototype.cpp
    runtime/JSGlobalObject.cpp
    runtime/JSIterator.cpp
    runtime/JSIteratorConstructor.cpp
    runtime/JSIteratorHelperPrototype.cpp
    runtime/JSIteratorPrototype.cpp
    runtime/JSONObject.cpp
    runtime/JSPromiseConstructor.cpp
    runtime/JSPromisePrototype.cpp
    runtime/JSTypedArrayViewConstructor.cpp
    runtime/JSTypedArrayViewPrototype.cpp
    runtime/MapConstructor.cpp
    runtime/MapIteratorPrototype.cpp
    runtime/MapPrototype.cpp
    runtime/MathObject.cpp
    runtime/NumberConstructor.cpp
    runtime/NumberPrototype.cpp
    runtime/ObjectConstructor.cpp
    runtime/ObjectPrototype.cpp
    runtime/ProxyConstructor.cpp
    runtime/ReflectObject.cpp
    runtime/RegExpConstructor.cpp
    runtime/RegExpPrototype.cpp
    runtime/RegExpStringIteratorPrototype.cpp
    runtime/SetIteratorPrototype.cpp
    runtime/SetPrototype.cpp
    runtime/StringConstructor.cpp
    runtime/StringIteratorPrototype.cpp
    runtime/StringPrototype.cpp
    runtime/SymbolConstructor.cpp
    runtime/SymbolPrototype.cpp
    runtime/TemporalDurationConstructor.cpp
    runtime/TemporalDurationPrototype.cpp
    runtime/TemporalInstantConstructor.cpp
    runtime/TemporalInstantPrototype.cpp
    runtime/TemporalNow.cpp
    runtime/TemporalObject.cpp
    runtime/TemporalPlainDateConstructor.cpp
    runtime/TemporalPlainDatePrototype.cpp
    runtime/TemporalPlainDateTimeConstructor.cpp
    runtime/TemporalPlainDateTimePrototype.cpp
    runtime/TemporalPlainMonthDayConstructor.cpp
    runtime/TemporalPlainMonthDayPrototype.cpp
    runtime/TemporalPlainTimeConstructor.cpp
    runtime/TemporalPlainTimePrototype.cpp
    runtime/TemporalPlainYearMonthConstructor.cpp
    runtime/TemporalPlainYearMonthPrototype.cpp
    runtime/TemporalZonedDateTimeConstructor.cpp
    runtime/TemporalZonedDateTimePrototype.cpp
    runtime/WeakMapPrototype.cpp
    runtime/WeakObjectRefPrototype.cpp
    runtime/WeakSetPrototype.cpp
    wasm/js/JSWebAssembly.cpp
    wasm/js/WebAssemblyArrayConstructor.cpp
    wasm/js/WebAssemblyArrayPrototype.cpp
    wasm/js/WebAssemblyCompileErrorConstructor.cpp
    wasm/js/WebAssemblyCompileErrorPrototype.cpp
    wasm/js/WebAssemblyExceptionConstructor.cpp
    wasm/js/WebAssemblyExceptionPrototype.cpp
    wasm/js/WebAssemblyGlobalConstructor.cpp
    wasm/js/WebAssemblyGlobalPrototype.cpp
    wasm/js/WebAssemblyInstanceConstructor.cpp
    wasm/js/WebAssemblyInstancePrototype.cpp
    wasm/js/WebAssemblyLinkErrorConstructor.cpp
    wasm/js/WebAssemblyLinkErrorPrototype.cpp
    wasm/js/WebAssemblyMemoryConstructor.cpp
    wasm/js/WebAssemblyMemoryPrototype.cpp
    wasm/js/WebAssemblyModuleConstructor.cpp
    wasm/js/WebAssemblyModulePrototype.cpp
    wasm/js/WebAssemblyRuntimeErrorConstructor.cpp
    wasm/js/WebAssemblyRuntimeErrorPrototype.cpp
    wasm/js/WebAssemblyStructConstructor.cpp
    wasm/js/WebAssemblyStructPrototype.cpp
    wasm/js/WebAssemblySuspendErrorConstructor.cpp
    wasm/js/WebAssemblySuspendErrorPrototype.cpp
    wasm/js/WebAssemblyTableConstructor.cpp
    wasm/js/WebAssemblyTablePrototype.cpp
    wasm/js/WebAssemblyTagConstructor.cpp
    wasm/js/WebAssemblyTagPrototype.cpp
)

list(APPEND JavaScriptCore_SOURCES
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCBuiltins.cpp
)

set(JavaScriptCore_FRAMEWORKS
    WTF
    bmalloc
)
if (USE_APPLE_INTERNAL_SDK)
    list(APPEND JavaScriptCore_FRAMEWORKS WebKitAdditions)
endif ()

if (USE_CAPSTONE)
    list(APPEND JavaScriptCore_LIBRARIES capstone)
endif ()

if (ATOMICS_REQUIRE_LIBATOMIC)
    list(APPEND JavaScriptCore_LIBRARIES atomic)
endif ()

set(JavaScriptCore_SCRIPTS_SOURCES_DIR "${JAVASCRIPTCORE_DIR}/Scripts")

# Top-level scripts should have a file extension, since they are invoked during the build.

set(JavaScriptCore_SCRIPTS_SOURCES
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/UpdateContents.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/cssmin.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/generate-combined-inspector-json.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/generate-js-builtins.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/inline-and-minify-stylesheets-and-scripts.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/jsmin.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/lazywriter.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/make-js-file-arrays.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/xxd.pl
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_combined_header.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_combined_implementation.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_internals_wrapper_header.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_internals_wrapper_implementation.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_separate_header.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_separate_implementation.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_wrapper_header.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generate_wrapper_implementation.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_generator.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_model.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/builtins_templates.py
    ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/wkbuiltins/wkbuiltins.py
)

# JavaScriptCore_SCRIPTS_DIR is the framework's PrivateHeaders here, which is where
# clients above WebKit look for the inspector protocol generator.
if (USE_FRAMEWORK_BUNDLES)
    list(APPEND JavaScriptCore_SCRIPTS_SOURCES
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/generate-inspector-protocol-bindings.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/cpp_generator.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/cpp_generator_templates.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_cpp_alternate_backend_dispatcher_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_cpp_backend_dispatcher_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_cpp_backend_dispatcher_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_cpp_frontend_dispatcher_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_cpp_frontend_dispatcher_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_cpp_protocol_types_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_cpp_protocol_types_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_js_backend_commands.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_backend_dispatcher_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_backend_dispatcher_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_configuration_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_configuration_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_frontend_dispatcher_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_internal_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_protocol_type_conversions_header.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_protocol_type_conversions_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generate_objc_protocol_types_implementation.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generator.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/generator_templates.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/models.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/objc_generator.py
        ${JAVASCRIPTCORE_DIR}/inspector/scripts/codegen/objc_generator_templates.py
    )
endif ()

# WebInspectorUI reads InspectorBackendCommands.js from JavaScriptCore_SCRIPTS_DIR.
list(APPEND JavaScriptCore_SCRIPTS_SOURCES ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorBackendCommands.js)

# The directory flattening performed below mirrors what the Mac port does with private headers.

foreach (_file ${JavaScriptCore_SCRIPTS_SOURCES})
    get_filename_component(_script "${_file}" NAME)
    add_custom_command(
        OUTPUT ${JavaScriptCore_SCRIPTS_DIR}/${_script}
        MAIN_DEPENDENCY ${_file}
        WORKING_DIRECTORY ${JavaScriptCore_DERIVED_SOURCES_DIR}
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_file} ${JavaScriptCore_SCRIPTS_DIR}/${_script}
        VERBATIM)
    list(APPEND JavaScriptCore_SCRIPTS ${JavaScriptCore_SCRIPTS_DIR}/${_script})
endforeach ()

# This is the default build variant for Xcode builds.
set(BUILD_VARIANTS
    "normal"
)

# Offline assembler arguments shared across settings extractor, offset extractor, and asm.rb.
set(OFFLINE_ASM_INCLUDE_DIRS "")
set(OFFLINE_ASM_ARGS "")
set(OFFLINE_ASM_FORMAT_ARGS "")
if (CMAKE_SYSTEM_NAME MATCHES "Linux")
    list(APPEND OFFLINE_ASM_FORMAT_ARGS --binary-format=ELF)
endif ()
if (MSVC AND NOT ENABLE_C_LOOP)
    list(APPEND OFFLINE_ASM_FORMAT_ARGS --platform=Windows)
endif ()
if (USE_APPLE_INTERNAL_SDK)
    list(APPEND OFFLINE_ASM_ARGS "--webkit-additions-path=${WebKitAdditions_HEADERS_DIR}")
    list(APPEND OFFLINE_ASM_INCLUDE_DIRS "-I${WebKitAdditions_HEADERS_DIR}")
endif ()

set(LLINT_ASM
    llint/InPlaceInterpreter.asm
    llint/InPlaceInterpreter64.asm
    llint/LowLevelInterpreter.asm
    llint/LowLevelInterpreter64.asm
)

set(OFFLINE_ASM
    offlineasm/arm64.rb
    offlineasm/arm64e.rb
    offlineasm/asm.rb
    offlineasm/ast.rb
    offlineasm/backends.rb
    offlineasm/cloop.rb
    offlineasm/config.rb
    offlineasm/instructions.rb
    offlineasm/offsets.rb
    offlineasm/opt.rb
    offlineasm/parser.rb
    offlineasm/registers.rb
    offlineasm/risc.rb
    offlineasm/riscv64.rb
    offlineasm/self_hash.rb
    offlineasm/settings.rb
    offlineasm/transform.rb
    offlineasm/x86.rb
)

set(GENERATOR
    generator/Argument.rb
    generator/Assertion.rb
    generator/Checkpoints.rb
    generator/DSL.rb
    generator/Fits.rb
    generator/GeneratedFile.rb
    generator/Metadata.rb
    generator/Opcode.rb
    generator/OpcodeGroup.rb
    generator/Options.rb
    generator/Section.rb
    generator/Template.rb
    generator/Type.rb
    generator/Wasm.rb
    generator/main.rb
)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/Bytecodes.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/InitBytecodes.asm ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeStructs.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeIndices.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeDumperGenerated.cpp
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/generator/main.rb
    DEPENDS ${GENERATOR} bytecode/BytecodeList.rb ${JAVASCRIPTCORE_DIR}/wasm/wasm.json
    COMMAND ${Ruby_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/generator/main.rb --bytecodes_h ${JavaScriptCore_DERIVED_SOURCES_DIR}/Bytecodes.h --init_bytecodes_asm ${JavaScriptCore_DERIVED_SOURCES_DIR}/InitBytecodes.asm --bytecode_structs_h ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeStructs.h --bytecode_indices_h ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeIndices.h ${JAVASCRIPTCORE_DIR}/bytecode/BytecodeList.rb --wasm_json ${JAVASCRIPTCORE_DIR}/wasm/wasm.json  --bytecode_dumper ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeDumperGenerated.cpp
    VERBATIM)
add_custom_target(Bytecodes DEPENDS "${JavaScriptCore_DERIVED_SOURCES_DIR}/Bytecodes.h")

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCWebPreferenceOptions.h
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/Scripts/PreferencesTemplates/JSCWebPreferenceOptions.h.erb
    DEPENDS ${WTF_SCRIPTS_DIR}/GeneratePreferences.rb ${WTF_SCRIPTS_DIR}/Preferences/UnifiedWebPreferences.yaml WTF_CopyPreferences ${WEB_PREFERENCES_ADDITIONS} ${WEBKITADDITIONS_HEADERS_DEPENDENCIES}
    COMMAND ${Ruby_EXECUTABLE} ${WTF_SCRIPTS_DIR}/GeneratePreferences.rb --frontend JavaScriptCore --outputDir "${JavaScriptCore_DERIVED_SOURCES_DIR}" --template ${JAVASCRIPTCORE_DIR}/Scripts/PreferencesTemplates/JSCWebPreferenceOptions.h.erb ${WTF_SCRIPTS_DIR}/Preferences/UnifiedWebPreferences.yaml ${WEB_PREFERENCES_ADDITIONS}
    VERBATIM)
add_custom_target(JSCWebPreferenceOptions DEPENDS "${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCWebPreferenceOptions.h")

string(TIMESTAMP BUILD_TIME "%s")

list(APPEND JavaScriptCore_HEADERS
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeStructs.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/Bytecodes.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCWebPreferenceOptions.h
)

if (WTF_CPU_X86_64)
    set(OFFLINE_ASM_BACKEND "X86_64")
elseif (WTF_CPU_ARM64)
    if (CMAKE_OSX_ARCHITECTURES STREQUAL "arm64e")
        set(OFFLINE_ASM_BACKEND "ARM64E")
    else ()
        set(OFFLINE_ASM_BACKEND "ARM64")
    endif ()
elseif (WTF_CPU_RISCV64)
    set(OFFLINE_ASM_BACKEND "RISCV64")
endif ()

if (NOT ENABLE_JIT)
    if (ENABLE_C_LOOP)
        set(OFFLINE_ASM_BACKEND "C_LOOP")
    endif ()
endif ()

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/AirOpcode.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/AirOpcodeGenerated.h
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/b3/air/AirOpcode.opcodes
    DEPENDS ${JAVASCRIPTCORE_DIR}/b3/air/opcode_generator.rb
    COMMAND ${Ruby_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/b3/air/opcode_generator.rb ${JAVASCRIPTCORE_DIR}/b3/air/AirOpcode.opcodes VERBATIM
    WORKING_DIRECTORY ${JavaScriptCore_DERIVED_SOURCES_DIR}
)

list(APPEND JavaScriptCore_HEADERS
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/AirOpcode.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/AirOpcodeGenerated.h
)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/LLIntDesiredSettings.h
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/offlineasm/generate_settings_extractor.rb
    DEPENDS ${LLINT_ASM} ${OFFLINE_ASM} ${JavaScriptCore_DERIVED_SOURCES_DIR}/InitBytecodes.asm
    COMMAND ${Ruby_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/offlineasm/generate_settings_extractor.rb -I${JavaScriptCore_DERIVED_SOURCES_DIR}/ ${OFFLINE_ASM_INCLUDE_DIRS} ${JAVASCRIPTCORE_DIR}/llint/LowLevelInterpreter.asm ${JavaScriptCore_DERIVED_SOURCES_DIR}/LLIntDesiredSettings.h ${OFFLINE_ASM_BACKEND} ${OFFLINE_ASM_ARGS}
    VERBATIM)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/LLIntDesiredOffsets.h
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/offlineasm/generate_offset_extractor.rb
    DEPENDS LLIntSettingsExtractor ${LLINT_ASM} ${OFFLINE_ASM} ${JavaScriptCore_DERIVED_SOURCES_DIR}/InitBytecodes.asm ${JavaScriptCore_DERIVED_SOURCES_DIR}/AirOpcode.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/WasmOps.h
    COMMAND ${Ruby_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/offlineasm/generate_offset_extractor.rb -I${JavaScriptCore_DERIVED_SOURCES_DIR}/ ${OFFLINE_ASM_INCLUDE_DIRS} ${JAVASCRIPTCORE_DIR}/llint/LowLevelInterpreter.asm $<TARGET_FILE:LLIntSettingsExtractor> ${JavaScriptCore_DERIVED_SOURCES_DIR}/LLIntDesiredOffsets.h ${OFFLINE_ASM_BACKEND} ${BUILD_VARIANTS} ${OFFLINE_ASM_ARGS}
    VERBATIM)

# JSCBuiltins

set(BUILTINS_GENERATOR_SCRIPTS
    ${JavaScriptCore_SCRIPTS_DIR}/wkbuiltins.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generator.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_model.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_templates.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_combined_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_combined_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_separate_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_separate_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_wrapper_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_wrapper_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_internals_wrapper_header.py
    ${JavaScriptCore_SCRIPTS_DIR}/builtins_generate_internals_wrapper_implementation.py
    ${JavaScriptCore_SCRIPTS_DIR}/generate-js-builtins.py
    ${JavaScriptCore_SCRIPTS_DIR}/lazywriter.py
)

set(JavaScriptCore_BUILTINS_SOURCES
    ${JAVASCRIPTCORE_DIR}/builtins/ArrayConstructor.js
    ${JAVASCRIPTCORE_DIR}/builtins/ArrayIteratorPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/ArrayPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/AsyncDisposableStackPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/AsyncIteratorPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/DisposableStackPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/FunctionPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/GeneratorPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/IteratorHelpers.js
    ${JAVASCRIPTCORE_DIR}/builtins/JSIteratorConstructor.js
    ${JAVASCRIPTCORE_DIR}/builtins/JSIteratorHelperPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/JSIteratorPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/MapConstructor.js
    ${JAVASCRIPTCORE_DIR}/builtins/MapPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/ObjectConstructor.js
    ${JAVASCRIPTCORE_DIR}/builtins/PromiseConstructor.js
    ${JAVASCRIPTCORE_DIR}/builtins/ProxyHelpers.js
    ${JAVASCRIPTCORE_DIR}/builtins/ReflectObject.js
    ${JAVASCRIPTCORE_DIR}/builtins/SetPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/TypedArrayConstructor.js
    ${JAVASCRIPTCORE_DIR}/builtins/TypedArrayPrototype.js
    ${JAVASCRIPTCORE_DIR}/builtins/WrapForValidIteratorPrototype.js
    ${JAVASCRIPTCORE_DIR}/inspector/InjectedScriptSource.js
)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCBuiltins.cpp ${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCBuiltins.h
    MAIN_DEPENDENCY ${JavaScriptCore_SCRIPTS_DIR}/generate-js-builtins.py
    DEPENDS ${JavaScriptCore_BUILTINS_SOURCES} ${BUILTINS_GENERATOR_SCRIPTS}
    COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/generate-js-builtins.py --framework JavaScriptCore --output-directory ${JavaScriptCore_DERIVED_SOURCES_DIR} --combined ${JavaScriptCore_BUILTINS_SOURCES}
    VERBATIM)
add_custom_target(JSCBuiltins DEPENDS "${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCBuiltins.h")

# We add the header files directly to the ADD_EXECUTABLE call instead of setting the
# OBJECT_DEPENDS property in LLIntOffsetsExtractor.cpp because generate_offset_extractor.rb and
# generate-bytecode-files may not regenerate the .h files in case the hash it calculates does not change.
# In this case, if some of the dependencies specified in the ADD_CUSTOM_COMMANDs above have
# changed the command will always be called because the mtime of the .h files will
# always be older than that of their dependencies.
# Additionally, setting the OBJECT_DEPENDS property will make the .h files a Makefile
# dependency of both LLIntOffsetsExtractor and LLIntOffsetsExtractor.cpp, so the command will
# actually be run multiple times!

WEBKIT_EXECUTABLE_DECLARE(LLIntSettingsExtractor)
set(LLIntSettingsExtractor_SOURCES
    ${JAVASCRIPTCORE_DIR}/llint/LLIntSettingsExtractor.cpp
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/LLIntDesiredSettings.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/Bytecodes.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeStructs.h
)

set(LLIntSettingsExtractor_PRIVATE_INCLUDE_DIRECTORIES
    $<TARGET_PROPERTY:JavaScriptCore,INCLUDE_DIRECTORIES>
    "${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS_DIR}/JavaScriptCore"
)

set(LLIntSettingsExtractor_FRAMEWORKS)
set(LLIntSettingsExtractor_DEPENDENCIES
    JavaScriptCore_CopyHeaders
    JavaScriptCore_CopyPrivateHeaders
    WTF_CopyHeaders
    bmalloc_CopyHeaders
)
# Only used for local analysis; skip the normal post-link steps.
set_property(TARGET LLIntSettingsExtractor PROPERTY SKIP_CODESIGN YES)
set_property(TARGET LLIntSettingsExtractor PROPERTY SKIP_DSYM YES)
WEBKIT_EXECUTABLE(LLIntSettingsExtractor)

# LLIntSettingsExtractor target needs to have a direct or indirect
# dependency to Bytecodes target for CMake Visual Studio generator to
# eliminate duplicated custom commands. Otherwise, Bytecodes.h will be
# generated in both projects.
add_dependencies(LLIntSettingsExtractor Bytecodes)

WEBKIT_EXECUTABLE_DECLARE(LLIntOffsetsExtractor)
set(LLIntOffsetsExtractor_SOURCES
    ${JAVASCRIPTCORE_DIR}/llint/LLIntOffsetsExtractor.cpp
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/LLIntDesiredOffsets.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/Bytecodes.h ${JavaScriptCore_DERIVED_SOURCES_DIR}/BytecodeStructs.h
)

set(LLIntOffsetsExtractor_PRIVATE_INCLUDE_DIRECTORIES
    $<TARGET_PROPERTY:JavaScriptCore,INCLUDE_DIRECTORIES>
    "${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS_DIR}/JavaScriptCore"
)

set(LLIntOffsetsExtractor_FRAMEWORKS)
set(LLIntOffsetsExtractor_DEPENDENCIES
    JSCBuiltins
    JavaScriptCore_CopyHeaders
    JavaScriptCore_CopyPrivateHeaders
    WTF_CopyHeaders
    bmalloc_CopyHeaders
)
# Only used for local analysis; skip the normal post-link steps.
set_property(TARGET LLIntOffsetsExtractor PROPERTY SKIP_CODESIGN YES)
set_property(TARGET LLIntOffsetsExtractor PROPERTY SKIP_DSYM YES)
WEBKIT_EXECUTABLE(LLIntOffsetsExtractor)

# The build system will execute asm.rb every time LLIntOffsetsExtractor's mtime is newer than
# LLIntAssembly.h's mtime. The problem we have here is: asm.rb has some built-in optimization
# that generates a checksum of the LLIntOffsetsExtractor binary, if the checksum of the new
# LLIntOffsetsExtractor matches, no output is generated. To make this target consistent and avoid
# running this command for every build, we artificially update LLIntAssembly.h's mtime (using touch)
# after every asm.rb run.
set(LLIntOutput LLIntAssembly.h)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/${LLIntOutput}
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/offlineasm/asm.rb
    DEPENDS LLIntOffsetsExtractor ${LLINT_ASM} ${OFFLINE_ASM} ${JavaScriptCore_DERIVED_SOURCES_DIR}/InitBytecodes.asm
    COMMAND ${CMAKE_COMMAND} -E env CMAKE_CXX_COMPILER_ID=${CMAKE_CXX_COMPILER_ID} GCC_OFFLINEASM_SOURCE_MAP=${GCC_OFFLINEASM_SOURCE_MAP} ${Ruby_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/offlineasm/asm.rb -I${JavaScriptCore_DERIVED_SOURCES_DIR}/ ${OFFLINE_ASM_INCLUDE_DIRS} ${JAVASCRIPTCORE_DIR}/llint/LowLevelInterpreter.asm $<TARGET_FILE:LLIntOffsetsExtractor> ${JavaScriptCore_DERIVED_SOURCES_DIR}/${LLIntOutput} ${BUILD_VARIANTS} ${OFFLINE_ASM_ARGS} ${OFFLINE_ASM_FORMAT_ARGS}
    COMMAND ${CMAKE_COMMAND} -E touch_nocreate ${JavaScriptCore_DERIVED_SOURCES_DIR}/${LLIntOutput}
    WORKING_DIRECTORY ${JavaScriptCore_DERIVED_SOURCES_DIR}
    VERBATIM)

# The explanation for not making LLIntAssembly.h part of the OBJECT_DEPENDS property of some of
# the .cpp files below is similar to the one in the previous comment. However, since these .cpp
# files are used to build JavaScriptCore itself, we can just add LLIntAssembly.h to JSC_HEADERS
# since it is used in the add_library() call at the end of this file.

# As there's poor toolchain support for using `.file` directives in
# inline asm (i.e. there's no way to avoid clashes with the `.file`
# directives generated by the C code in the compilation unit), we
# introduce a postprocessing pass for the asm that gets assembled into
# an object file. We only need to do this for LowLevelInterpreter.cpp
# and cmake doesn't allow us to introduce a compiler wrapper for a
# single source file, so we need to create a separate target for it.
add_library(LowLevelInterpreterLib OBJECT llint/LowLevelInterpreter.cpp
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/${LLIntOutput})

# WebAssembly generator

macro(GENERATE_PYTHON _generator _additional_deps _input _output)
    add_custom_command(
        OUTPUT ${_output}
        MAIN_DEPENDENCY ${_generator}
        DEPENDS ${_input} ${_additional_deps}
        COMMAND ${PYTHON_EXECUTABLE} ${_generator} ${_input} ${_output}
        VERBATIM)
    list(APPEND JavaScriptCore_HEADERS ${_output})
    WEBKIT_ADD_SOURCE_DEPENDENCIES(${_input} ${_output})
endmacro()
GENERATE_PYTHON(${CMAKE_CURRENT_SOURCE_DIR}/wasm/generateWasmOpsHeader.py ${CMAKE_CURRENT_SOURCE_DIR}/wasm/generateWasm.py ${CMAKE_CURRENT_SOURCE_DIR}/wasm/wasm.json ${JavaScriptCore_DERIVED_SOURCES_DIR}/WasmOps.h)
GENERATE_PYTHON(${CMAKE_CURRENT_SOURCE_DIR}/wasm/generateWasmOMGIRGeneratorInlinesHeader.py ${CMAKE_CURRENT_SOURCE_DIR}/wasm/generateWasm.py ${CMAKE_CURRENT_SOURCE_DIR}/wasm/wasm.json ${JavaScriptCore_DERIVED_SOURCES_DIR}/WasmOMGIRGeneratorInlines.h)

# LUT generator

set(HASH_LUT_GENERATOR ${CMAKE_CURRENT_SOURCE_DIR}/create_hash_table)
macro(GENERATE_HASH_LUT _input _output)
    add_custom_command(
        OUTPUT ${_output}
        MAIN_DEPENDENCY ${HASH_LUT_GENERATOR}
        DEPENDS ${_input}
        COMMAND ${PERL_EXECUTABLE} ${HASH_LUT_GENERATOR} ${_input} > ${_output}
        VERBATIM)
    list(APPEND JavaScriptCore_HEADERS ${_output})
    WEBKIT_ADD_SOURCE_DEPENDENCIES(${_input} ${_output})
endmacro()

# GENERATOR 1-A: LUT creator

foreach (_file ${JavaScriptCore_OBJECT_LUT_SOURCES})
    get_filename_component(_name ${_file} NAME_WE)
    GENERATE_HASH_LUT(${CMAKE_CURRENT_SOURCE_DIR}/${_file} ${JavaScriptCore_DERIVED_SOURCES_DIR}/${_name}.lut.h)
endforeach ()

set(JavaScriptCore_PUBLIC_FRAMEWORK_HEADERS
    API/JSBase.h
    API/JSContextRef.h
    API/JSObjectRef.h
    API/JSStringRef.h
    API/JSTypedArray.h
    API/JSValueRef.h
    API/JavaScript.h
    API/WebKitAvailability.h
)

set(JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/Bytecodes.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCBuiltins.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/JSCWebPreferenceOptions.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/WasmOps.h

    ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorAlternateBackendDispatchers.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorBackendDispatchers.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorFrontendDispatchers.h
    ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorProtocolObjects.h

    config.h

    API/APICallbackFunction.h
    API/APICast.h
    API/APIIntegrityPrivate.h
    API/JSAPIValueWrapper.h
    API/JSBase.h
    API/JSBasePrivate.h
    API/JavaScript.h
    API/JavaScriptCore.h
    API/JSCTestRunnerUtils.h
    API/JSCallbackConstructor.h
    API/JSCallbackObject.h
    API/JSClassRef.h
    API/JSContext.h
    API/JSContextInternal.h
    API/JSContextPrivate.h
    API/JSContextRef.h
    API/JSContextRefInspectorSupport.h
    API/JSContextRefPrivate.h
    API/JSExport.h
    API/JSHeapFinalizerPrivate.h
    API/JSLockRefPrivate.h
    API/JSManagedValue.h
    API/JSMarkingConstraintPrivate.h
    API/JSObjectRef.h
    API/JSObjectRefPrivate.h
    API/JSRemoteInspector.h
    API/JSRetainPtr.h
    API/JSScript.h
    API/JSScriptRefPrivate.h
    API/JSStringRef.h
    API/JSStringRefCF.h
    API/JSStringRefCPP.h
    API/JSStringRefPrivate.h
    API/JSStringRefPtr.h
    API/JSTypedArray.h
    API/JSValue.h
    API/JSValueInternal.h
    API/JSValuePrivate.h
    API/JSValueRef.h
    API/JSVirtualMachine.h
    API/JSVirtualMachineInternal.h
    API/JSVirtualMachinePrivate.h
    API/JSWeakObjectMapRefInternal.h
    API/JSWeakObjectMapRefPrivate.h
    API/JSWeakPrivate.h
    API/JSWeakValue.h
    API/OpaqueJSString.h

    API/glib/JSAPIWrapperGlobalObject.h
    API/glib/JSCAutocleanups.h
    API/glib/JSCCallbackFunction.h
    API/glib/JSCClassPrivate.h
    API/glib/JSCContextInternal.h
    API/glib/JSCContextPrivate.h
    API/glib/JSCExceptionPrivate.h
    API/glib/JSCGLibWrapperObject.h
    API/glib/JSCOptions.h
    API/glib/JSCValuePrivate.h
    API/glib/JSCVirtualMachinePrivate.h
    API/glib/JSCWrapperMap.h

    assembler/ARM64Assembler.h
    assembler/ARM64EAssembler.h
    assembler/ARM64Registers.h
    assembler/AbortReason.h
    assembler/AbstractMacroAssembler.h
    assembler/AllowMacroScratchRegisterUsage.h
    assembler/AssemblerBuffer.h
    assembler/AssemblerCommon.h
    assembler/AssemblyComments.h
    assembler/CPU.h
    assembler/CodeLocation.h
    assembler/DisallowMacroScratchRegisterUsage.h
    assembler/FastJITPermissions.h
    assembler/JITOperationList.h
    assembler/JITOperationValidation.h
    assembler/LinkBuffer.h
    assembler/MacroAssembler.h
    assembler/MacroAssemblerARM64.h
    assembler/MacroAssemblerARM64E.h
    assembler/MacroAssemblerCodeRef.h
    assembler/MacroAssemblerHelpers.h
    assembler/MacroAssemblerX86_64.h
    assembler/MaxFrameExtentForSlowPathCall.h
    assembler/OSCheck.h
    assembler/Printer.h
    assembler/ProbeContext.h
    assembler/ProbeStack.h
    assembler/RegisterInfo.h
    assembler/SecureARM64EHashPins.h
    assembler/SecureARM64EHashPinsInlines.h
    assembler/TargetAssemblerDefinitions.h
    assembler/X86Assembler.h
    assembler/X86_64Registers.h

    b3/air/AirDisassembler.h
    b3/B3CanonicalizePrePostIncrements.h
    b3/B3Common.h
    b3/B3Compile.h
    b3/B3Type.h
    b3/B3ValueRep.h
    b3/testb3.h

    builtins/BuiltinExecutables.h
    builtins/BuiltinNames.h
    builtins/BuiltinUtils.h

    bytecode/ArithProfile.h
    bytecode/ArrayAllocationProfile.h
    bytecode/ArrayProfile.h
    bytecode/BytecodeBasicBlock.h
    bytecode/BytecodeConventions.h
    bytecode/BytecodeGeneratorification.h
    bytecode/BytecodeIndex.h
    bytecode/BytecodeIntrinsicRegistry.h
    bytecode/CallEdge.h
    bytecode/CallLinkInfo.h
    bytecode/CallLinkInfoBase.h
    bytecode/CallMode.h
    bytecode/CallVariant.h
    bytecode/ChainedWatchpoint.h
    bytecode/CodeBlock.h
    bytecode/CodeBlockHash.h
    bytecode/CodeBlockInlines.h
    bytecode/CodeBlockJettisoningWatchpoint.h
    bytecode/CodeBlockWithJITType.h
    bytecode/CodeOrigin.h
    bytecode/CodeType.h
    bytecode/ComplexGetStatus.h
    bytecode/DataFormat.h
    bytecode/DeferredCompilationCallback.h
    bytecode/DeferredSourceDump.h
    bytecode/DFGExitProfile.h
    bytecode/DirectEvalCodeCache.h
    bytecode/ExecutableInfo.h
    bytecode/ExecutionCounter.h
    bytecode/ExitingInlineKind.h
    bytecode/ExitingJITType.h
    bytecode/ExitKind.h
    bytecode/ExpressionInfo.h
    bytecode/ExpressionInfoInlines.h
    bytecode/HandlerInfo.h
    bytecode/ICStatusMap.h
    bytecode/InlineAccess.h
    bytecode/InlineCallFrame.h
    bytecode/InlineCallFrameSet.h
    bytecode/Instruction.h
    bytecode/InstructionStream.h
    bytecode/InternalFunctionAllocationProfile.h
    bytecode/IterationModeMetadata.h
    bytecode/JumpTable.h
    bytecode/LazyOperandValueProfile.h
    bytecode/LazyValueProfile.h
    bytecode/LineColumn.h
    bytecode/LinkTimeConstant.h
    bytecode/MetadataTable.h
    bytecode/MethodOfGettingAValueProfile.h
    bytecode/ObjectAllocationProfile.h
    bytecode/ObjectPropertyCondition.h
    bytecode/ObjectPropertyConditionSet.h
    bytecode/Opcode.h
    bytecode/OpcodeSize.h
    bytecode/Operands.h
    bytecode/OperandsInlines.h
    bytecode/ParseHash.h
    bytecode/PolyProtoAccessChain.h
    bytecode/PreciseJumpTargets.h
    bytecode/PropertyCondition.h
    bytecode/PutByIdFlags.h
    bytecode/ReduceWhitespace.h
    bytecode/SourceID.h
    bytecode/SpeculatedType.h
    bytecode/StructureSet.h
    bytecode/SuperSampler.h
    bytecode/ToThisStatus.h
    bytecode/TrackedReferences.h
    bytecode/TypeLocation.h
    bytecode/TypeLocationInlines.h
    bytecode/UnlinkedCodeBlock.h
    bytecode/UnlinkedEvalCodeBlock.h
    bytecode/UnlinkedFunctionCodeBlock.h
    bytecode/UnlinkedFunctionExecutable.h
    bytecode/UnlinkedGlobalCodeBlock.h
    bytecode/UnlinkedMetadataTable.h
    bytecode/UnlinkedModuleProgramCodeBlock.h
    bytecode/UnlinkedProgramCodeBlock.h
    bytecode/ValueProfile.h
    bytecode/ValueRecovery.h
    bytecode/VariableWriteFireDetail.h
    bytecode/VariableWriteFireDetailInlines.h
    bytecode/VirtualRegister.h
    bytecode/Watchpoint.h

    bytecompiler/StaticPropertyAnalysis.h

    debugger/Breakpoint.h
    debugger/Debugger.h
    debugger/DebuggerCallFrame.h
    debugger/DebuggerParseData.h
    debugger/DebuggerPrimitives.h
    debugger/ScriptProfilingScope.h

    dfg/DFGCPSRethreadingPhase.h
    dfg/DFGCodeOriginPool.h
    dfg/DFGCommon.h
    dfg/DFGCSEPhase.h
    dfg/DFGDoesGCCheck.h
    dfg/DFGInPlaceAbstractState.h
    dfg/DFGLiveCatchVariablePreservationPhase.h
    dfg/DFGMinifiedID.h
    dfg/DFGRegisteredStructure.h
    dfg/DFGRegisteredStructureSet.h

    domjit/DOMJITAbstractHeap.h
    domjit/DOMJITCallDOMGetterSnippet.h
    domjit/DOMJITEffect.h
    domjit/DOMJITGetterSetter.h
    domjit/DOMJITHeapRange.h
    domjit/DOMJITSignature.h

    ftl/FTLAbbreviatedTypes.h
    ftl/FTLCommonValues.h
    ftl/FTLExitArgument.h
    ftl/FTLExitArgumentForOperand.h
    ftl/FTLExitValue.h
    ftl/FTLFormattedValue.h
    ftl/FTLLocation.h
    ftl/FTLOSREntry.h
    ftl/FTLRecoveryOpcode.h
    ftl/FTLSaveRestore.h
    ftl/FTLSlowPathCallKey.h
    ftl/FTLStackmapArgumentList.h
    ftl/FTLThunks.h
    ftl/FTLValueFromBlock.h
    ftl/FTLValueRange.h

    heap/AbstractSlotVisitor.h
    heap/AbstractSlotVisitorInlines.h
    heap/AlignedMemoryAllocator.h
    heap/AllocationFailureMode.h
    heap/Allocator.h
    heap/AllocatorInlines.h
    heap/AllocatorForMode.h
    heap/BlockDirectory.h
    heap/BlockDirectoryBits.h
    heap/BlockDirectoryInlines.h
    heap/CellAttributes.h
    heap/CellContainer.h
    heap/CellContainerInlines.h
    heap/CellState.h
    heap/CollectionScope.h
    heap/Collector.h
    heap/CollectorInlines.h
    heap/CollectorPhase.h
    heap/CompleteSubspace.h
    heap/CompleteSubspaceInlines.h
    heap/ConstraintConcurrency.h
    heap/ConstraintParallelism.h
    heap/ConstraintVolatility.h
    heap/DeferGC.h
    heap/DeferGCInlines.h
    heap/DeleteAllCodeEffort.h
    heap/DestructionMode.h
    heap/EdenGCActivityCallback.h
    heap/FastMallocAlignedMemoryAllocator.h
    heap/FreeList.h
    heap/FreeListInlines.h
    heap/FullGCActivityCallback.h
    heap/GCActivityCallback.h
    heap/GCAssertions.h
    heap/GCCompletionCallback.h
    heap/GCConductor.h
    heap/GCDeferralContext.h
    heap/GCIncomingRefCounted.h
    heap/GCIncomingRefCountedInlines.h
    heap/GCIncomingRefCountedSet.h
    heap/GCLogging.h
    heap/GCMemoryOperations.h
    heap/GCOwnedDataScope.h
    heap/GCRequest.h
    heap/GCSegmentedArray.h
    heap/GCSegmentedArrayInlines.h
    heap/Handle.h
    heap/HandleForward.h
    heap/HandleTypes.h
    heap/Heap.h
    heap/HeapAnalyzer.h
    heap/HeapCell.h
    heap/HeapCellInlines.h
    heap/HeapCellType.h
    heap/HeapInlines.h
    heap/HeapIterationScope.h
    heap/HeapObserver.h
    heap/HeapProfiler.h
    heap/HeapSnapshotBuilder.h
    heap/IncrementalSweeper.h
    heap/IsoCellSet.h
    heap/IsoHeapCellType.h
    heap/IsoInlinedHeapCellType.h
    heap/IsoSubspace.h
    heap/IsoSubspaceInlines.h
    heap/LocalAllocator.h
    heap/LocalAllocatorInlines.h
    heap/MachineStackMarker.h
    heap/MarkStack.h
    heap/MarkedBlock.h
    heap/MarkedBlockInlines.h
    heap/MarkedBlockSet.h
    heap/MarkedSpace.h
    heap/MarkedSpaceInlines.h
    heap/MarkingConstraint.h
    heap/MutatorState.h
    heap/PackedCellPtr.h
    heap/PreciseAllocation.h
    heap/PreciseSubspace.h
    heap/RegisterState.h
    heap/RootMarkReason.h
    heap/RunningScope.h
    heap/SlotVisitor.h
    heap/SlotVisitorInlines.h
    heap/SlotVisitorMacros.h
    heap/Strong.h
    heap/StrongBlock.h
    heap/StrongForward.h
    heap/StrongInlines.h
    heap/StrongSet.h
    heap/Subspace.h
    heap/SubspaceInlines.h
    heap/Synchronousness.h
    heap/TinyBloomFilter.h
    heap/VerifierSlotVisitor.h
    heap/VisitRaceKey.h
    heap/Weak.h
    heap/WeakBlock.h
    heap/WeakHandleOwner.h
    heap/WeakImpl.h
    heap/WeakInlines.h
    heap/WeakInlinesLight.h
    heap/WeakSet.h
    heap/WeakSetInlines.h

    inspector/AsyncStackTrace.h
    inspector/ConsoleMessage.h
    inspector/ContentSearchUtilities.h
    inspector/IdentifiersFactory.h
    inspector/InjectedScript.h
    inspector/InjectedScriptBase.h
    inspector/InjectedScriptHost.h
    inspector/InjectedScriptManager.h
    inspector/InjectedScriptModule.h
    inspector/InspectorAgentBase.h
    inspector/InspectorAgentRegistry.h
    inspector/InspectorBackendDispatcher.h
    inspector/InspectorEnvironment.h
    inspector/InspectorFrontendChannel.h
    inspector/InspectorFrontendRouter.h
    inspector/InspectorProtocolTypes.h
    inspector/InspectorTarget.h
    inspector/PerGlobalObjectWrapperWorld.h
    inspector/ScriptArguments.h
    inspector/ScriptCallFrame.h
    inspector/ScriptCallStack.h
    inspector/ScriptCallStackFactory.h
    inspector/ScriptFunctionCall.h

    inspector/agents/InspectorAgent.h
    inspector/agents/InspectorAuditAgent.h
    inspector/agents/InspectorConsoleAgent.h
    inspector/agents/InspectorDebuggerAgent.h
    inspector/agents/InspectorHeapAgent.h
    inspector/agents/InspectorRuntimeAgent.h
    inspector/agents/InspectorScriptProfilerAgent.h
    inspector/agents/InspectorTargetAgent.h

    inspector/augmentable/AugmentableInspectorControllerClient.h

    inspector/remote/RemoteAutomationTarget.h
    inspector/remote/RemoteConnectionToTarget.h
    inspector/remote/RemoteControllableTarget.h
    inspector/remote/RemoteInspectionTarget.h
    inspector/remote/RemoteInspector.h

    interpreter/CachedCall.h
    interpreter/CachedCallInlines.h
    interpreter/CalleeBits.h
    interpreter/CallFrame.h
    interpreter/CallFrameInlines.h
    interpreter/CheckpointOSRExitSideState.h
    interpreter/CLoopStack.h
    interpreter/CLoopStackInlines.h
    interpreter/EntryFrame.h
    interpreter/FrameTracers.h
    interpreter/Interpreter.h
    interpreter/MicrotaskCall.h
    interpreter/MicrotaskCallInlines.h
    interpreter/ProtoCallFrame.h
    interpreter/ProtoCallFrameInlines.h
    interpreter/Register.h
    interpreter/RegisterInlines.h
    interpreter/ShadowChicken.h
    interpreter/ShadowChickenInlines.h
    interpreter/StackVisitor.h
    interpreter/VMEntryRecord.h

    jit/AssemblyHelpers.h
    jit/AssemblyHelpersSpoolers.h
    jit/BaselineJITRegisters.h
    jit/CallFrameShuffleData.h
    jit/CCallHelpers.h
    jit/ExecutableAllocator.h
    jit/ExecutableMemoryHandle.h
    jit/FPRInfo.h
    jit/GCAwareJITStubRoutine.h
    jit/GPRInfo.h
    jit/JITAllocator.h
    jit/JITCode.h
    jit/JITCodeMap.h
    jit/JITCompilation.h
    jit/JITCompilationEffort.h
    jit/JITCompilationMode.h
    jit/JITMathICForwards.h
    jit/JITOperations.h
    jit/JITStubRoutine.h
    jit/JITThunks.h
    jit/OperationResult.h
    jit/PCToCodeOriginMap.h
    jit/PolymorphicCallStubRoutine.h
    jit/Reg.h
    jit/RegisterAtOffset.h
    jit/RegisterAtOffsetList.h
    jit/RegisterMap.h
    jit/RegisterSet.h
    jit/SIMDInfo.h
    jit/SIMDShuffle.h
    jit/SimpleRegisterAllocator.h
    jit/ScratchRegisterAllocator.h
    jit/Snippet.h
    jit/SnippetParams.h
    jit/SnippetSlowPathCalls.h
    jit/SpillRegistersMode.h
    jit/TagRegistersMode.h
    jit/ThunkGenerator.h
    jit/Width.h

    llint/InPlaceInterpreter.h
    llint/LLIntCLoop.h
    llint/LLIntCommon.h
    llint/LLIntEntrypoint.h
    llint/LLIntExceptions.h
    llint/LLIntOfflineAsmConfig.h
    llint/LLIntOpcode.h
    llint/LLIntPCRanges.h
    llint/LLIntThunks.h

    lol/LOLJIT.h
    lol/LOLRegisterAllocator.h

    parser/Lexer.h
    parser/LexerUnicodeProperties.h
    parser/ParserArena.h
    parser/ParserError.h
    parser/ParserModes.h
    parser/ParserTokens.h
    parser/ResultType.h
    parser/SourceCharacters.h
    parser/SourceCode.h
    parser/SourceProvider.h
    parser/SourceProviderCache.h
    parser/SourceProviderCacheItem.h
    parser/SourceTaintedness.h
    parser/UnlinkedSourceCode.h
    parser/VariableEnvironment.h
    parser/VariableEnvironmentInlines.h

    profiler/ProfilerBytecode.h
    profiler/ProfilerBytecodeSequence.h
    profiler/ProfilerBytecodes.h
    profiler/ProfilerCompilation.h
    profiler/ProfilerCompilationKind.h
    profiler/ProfilerCompiledBytecode.h
    profiler/ProfilerDatabase.h
    profiler/ProfilerDumper.h
    profiler/ProfilerEvent.h
    profiler/ProfilerExecutionCounter.h
    profiler/ProfilerJettisonReason.h
    profiler/ProfilerOSRExit.h
    profiler/ProfilerOSRExitSite.h
    profiler/ProfilerOrigin.h
    profiler/ProfilerOriginStack.h
    profiler/ProfilerProfiledBytecodes.h
    profiler/ProfilerUID.h

    runtime/AbstractModuleRecord.h
    runtime/ArgList.h
    runtime/ArgumentsMode.h
    runtime/ArityCheckMode.h
    runtime/ArrayBuffer.h
    runtime/ArrayBufferSharingMode.h
    runtime/ArrayBufferView.h
    runtime/ArrayConstructor.h
    runtime/ArrayConventions.h
    runtime/ArrayIteratorPrototype.h
    runtime/ArrayPrototype.h
    runtime/ArrayStorage.h
    runtime/ArrayStorageInlines.h
    runtime/AsyncIteratorPrototype.h
    runtime/AuxiliaryBarrier.h
    runtime/AuxiliaryBarrierInlines.h
    runtime/BasicBlockLocation.h
    runtime/BatchedTransitionOptimizer.h
    runtime/BigInt64Array.h
    runtime/BigIntConstructor.h
    runtime/BigInteger.h
    runtime/BigIntObject.h
    runtime/BigIntPrototype.h
    runtime/BigUint64Array.h
    runtime/BooleanObject.h
    runtime/BooleanPrototype.h
    runtime/BrandedStructure.h
    runtime/BufferMemoryHandle.h
    runtime/Butterfly.h
    runtime/ButterflyInlines.h
    runtime/ButterflyInlinesLight.h
    runtime/BytecodeCacheError.h
    runtime/CachePayload.h
    runtime/CacheableIdentifier.h
    runtime/CacheableIdentifierInlines.h
    runtime/CachedBytecode.h
    runtime/CachedTypes.h
    runtime/CacheUpdate.h
    runtime/CagedBarrierPtr.h
    runtime/CallData.h
    runtime/TopExceptionScope.h
    runtime/ClassInfo.h
    runtime/CloneBase.h
    runtime/CloneDeserializerBase.h
    runtime/CloneSerializerBase.h
    runtime/ClonedArguments.h
    runtime/CodeSpecializationKind.h
    runtime/CompilationResult.h
    runtime/CompileTimeHostFunctionList.h
    runtime/Completion.h
    runtime/Concurrency.h
    runtime/ConcurrentJSLock.h
    runtime/ConfigFile.h
    runtime/ConsoleClient.h
    runtime/ConsoleTypes.h
    runtime/ConstantMode.h
    runtime/ConstructAbility.h
    runtime/ConstructData.h
    runtime/ConstructorKind.h
    runtime/ControlFlowProfiler.h
    runtime/CrossTaskToken.h
    runtime/CustomGetterSetter.h
    runtime/CyclicModuleRecord.h
    runtime/DOMAnnotation.h
    runtime/DataView.h
    runtime/DateInstance.h
    runtime/DeferredWorkTimer.h
    runtime/DeferTermination.h
    runtime/DefinePropertyAttributes.h
    runtime/DeletePropertySlot.h
    runtime/DirectArguments.h
    runtime/DirectArgumentsOffset.h
    runtime/DirectEvalExecutable.h
    runtime/DisallowScope.h
    runtime/DisallowVMEntry.h
    runtime/DOMAttributeGetterSetter.h
    runtime/DumpContext.h
    runtime/ECMAMode.h
    runtime/EmbedderArrayLike.h
    runtime/EncodedValueDescriptor.h
    runtime/EnsureStillAliveHere.h
    runtime/EnumerationMode.h
    runtime/Error.h
    runtime/ErrorHandlingScope.h
    runtime/ErrorInstance.h
    runtime/ErrorPrototype.h
    runtime/ErrorType.h
    runtime/EvacuatedStack.h
    runtime/EvalExecutable.h
    runtime/Exception.h
    runtime/ExceptionEventLocation.h
    runtime/ExceptionExpectation.h
    runtime/ExceptionFuzz.h
    runtime/ExceptionHelpers.h
    runtime/ExceptionScope.h
    runtime/ExecutableBase.h
    runtime/ExecutableBaseInlines.h
    runtime/Float16Array.h
    runtime/Float32Array.h
    runtime/Float64Array.h
    runtime/Forward.h
    runtime/FunctionConstructor.h
    runtime/FunctionExecutable.h
    runtime/FunctionExecutableDump.h
    runtime/FunctionHasExecutedCache.h
    runtime/FunctionPrototype.h
    runtime/FunctionRareData.h
    runtime/FuzzerAgent.h
    runtime/Gate.h
    runtime/GeneratorFunctionConstructor.h
    runtime/GeneratorFunctionPrototype.h
    runtime/GeneratorPrototype.h
    runtime/GenericArgumentsImpl.h
    runtime/GenericArgumentsImplInlines.h
    runtime/GenericOffset.h
    runtime/GenericTypedArrayView.h
    runtime/GenericTypedArrayViewInlines.h
    runtime/GetPutInfo.h
    runtime/GetterSetter.h
    runtime/GetVM.h
    runtime/GlobalExecutable.h
    runtime/GlobalObjectMethodTable.h
    runtime/HashMapHelper.h
    runtime/HasOwnPropertyCache.h
    runtime/HasOwnPropertyCacheInlines.h
    runtime/ISO8601.h
    runtime/Identifier.h
    runtime/IdentifierInlines.h
    runtime/Identifiers.h
    runtime/ImplementationVisibility.h
    runtime/ImportMap.h
    runtime/IndexingHeader.h
    runtime/IndexingType.h
    runtime/IndexingTypeInlines.h
    runtime/IndirectEvalExecutable.h
    runtime/InferredValue.h
    runtime/InitializeThreading.h
    runtime/InlineAttribute.h
    runtime/Int16Array.h
    runtime/Int32Array.h
    runtime/Int8Array.h
    runtime/InternalFunction.h
    runtime/IntlObject.h
    runtime/Intrinsic.h
    runtime/IterationKind.h
    runtime/IteratorOperations.h
    runtime/JSArray.h
    runtime/JSArrayBufferConstructor.h
    runtime/JSArrayBufferPrototype.h
    runtime/JSArrayBufferView.h
    runtime/JSArrayBufferViewInlines.h
    runtime/JSArrayBufferViewInlinesLight.h
    runtime/JSArrayInlines.h
    runtime/JSArrayIterator.h
    runtime/JSArrayIteratorInlines.h
    runtime/JSArrayBuffer.h
    runtime/JSBigInt.h
    runtime/JSBigIntInlines.h
    runtime/JSBoundFunction.h
    runtime/JSCBytecodeCacheVersion.h
    runtime/JSCConfig.h
    runtime/JSCInlines.h
    runtime/JSCJSValue.h
    runtime/JSCJSValueBigInt.h
    runtime/JSCJSValueCell.h
    runtime/JSCJSValueInlines.h
    runtime/JSCJSValuePropertyInlines.h
    runtime/JSCJSValueStructure.h
    runtime/JSCallee.h
    runtime/JSCalleeInlines.h
    runtime/JSCast.h
    runtime/JSCell.h
    runtime/JSCellButterfly.h
    runtime/JSCellInlines.h
    runtime/JSPIContext.h
    runtime/JSPIContextInlines.h
    runtime/JSCPtrTag.h
    runtime/JSCTimeZone.h
    runtime/JSCustomGetterFunction.h
    runtime/JSCustomSetterFunction.h
    runtime/JSDataView.h
    runtime/JSDataViewPrototype.h
    runtime/JSDateMath.h
    runtime/JSDestructibleObject.h
    runtime/JSDestructibleObjectHeapCellType.h
    runtime/JSEmbedderArrayLike.h
    runtime/JSExportMacros.h
    runtime/JSFloat16Array.h
    runtime/JSFloat32Array.h
    runtime/JSFloat64Array.h
    runtime/JSFunction.h
    runtime/JSFunctionInlines.h
    runtime/JSFunctionWithFields.h
    runtime/JSGenerator.h
    runtime/JSGeneratorFunction.h
    runtime/JSGenericTypedArrayView.h
    runtime/JSGenericTypedArrayViewConstructor.h
    runtime/JSGenericTypedArrayViewInlines.h
    runtime/JSGenericTypedArrayViewInlinesLight.h
    runtime/JSGenericTypedArrayViewPrototype.h
    runtime/JSGenericTypedArrayViewPrototypeInlines.h
    runtime/JSGlobalLexicalEnvironment.h
    runtime/JSGlobalObject.h
    runtime/JSGlobalObjectFunctions.h
    runtime/JSGlobalObjectInlines.h
    runtime/JSGlobalProxy.h
    runtime/JSGlobalProxyInlines.h
    runtime/JSInt16Array.h
    runtime/JSInt32Array.h
    runtime/JSInt8Array.h
    runtime/JSInternalFieldObjectImpl.h
    runtime/JSIteratorPrototype.h
    runtime/JSLexicalEnvironment.h
    runtime/JSLock.h
    runtime/JSMap.h
    runtime/JSMapInlines.h
    runtime/JSMapIterator.h
    runtime/JSMicrotaskDispatcher.h
    runtime/MapIteratorPrototype.h
    runtime/MapIteratorPrototypeInlines.h
    runtime/JSMicrotask.h
    runtime/JSModuleEnvironment.h
    runtime/JSModuleNamespaceObject.h
    runtime/JSModuleRecord.h
    runtime/JSNativeStdFunction.h
    runtime/JSONCache.h
    runtime/JSObject.h
    runtime/JSObjectInlines.h
    runtime/JSONObject.h
    runtime/JSOrderedHashTable.h
    runtime/JSOrderedHashTableHelper.h
    runtime/JSPromise.h
    runtime/JSPromiseConstructor.h
    runtime/JSPropertyNameEnumerator.h
    runtime/JSRunLoopTimer.h
    runtime/JSScope.h
    runtime/JSScopeInlines.h
    runtime/JSSegmentedVariableObject.h
    runtime/JSSentinel.h
    runtime/JSSentinelInlines.h
    runtime/JSSet.h
    runtime/JSSetInlines.h
    runtime/JSSetIterator.h
    runtime/JSSetIteratorInlines.h
    runtime/SetIteratorPrototype.h
    runtime/SetIteratorPrototypeInlines.h
    runtime/JSSourceCode.h
    runtime/JSSourceCodeInlines.h
    runtime/JSString.h
    runtime/JSStringInlines.h
    runtime/JSStringIterator.h
    runtime/JSStringIteratorInlines.h
    runtime/JSStringJoiner.h
    runtime/JSSymbolTableObject.h
    runtime/JSTemplateObjectDescriptor.h
    runtime/JSType.h
    runtime/JSTypeInfo.h
    runtime/JSTypedArrayConstructors.h
    runtime/JSTypedArrayPrototypes.h
    runtime/JSTypedArrayViewPrototype.h
    runtime/JSTypedArrays.h
    runtime/JSUint16Array.h
    runtime/JSUint32Array.h
    runtime/JSUint8Array.h
    runtime/JSUint8ClampedArray.h
    runtime/JSWithScope.h
    runtime/JSWrapperObject.h
    runtime/KeyAtomStringCache.h
    runtime/KeyAtomStringCacheInlines.h
    runtime/LazyClassStructure.h
    runtime/LazyClassStructureInlines.h
    runtime/LazyProperty.h
    runtime/LazyPropertyInlines.h
    runtime/LeafExecutable.h
    runtime/Lookup.h
    runtime/MachineContext.h
    runtime/MarkedVector.h
    runtime/MatchResult.h
    runtime/MathCommon.h
    runtime/MathObject.h
    runtime/MegamorphicCache.h
    runtime/MemoryMode.h
    runtime/MemoryStatistics.h
    runtime/Microtask.h
    runtime/MicrotaskQueue.h
    runtime/MicrotaskQueueInlines.h
    runtime/ModuleGraphLoadingState.h
    runtime/ModuleLoaderPayload.h
    runtime/ModuleLoadingContext.h
    runtime/ModuleMap.h
    runtime/ModuleProgramExecutable.h
    runtime/ModuleRegistryEntry.h
    runtime/NativeCallee.h
    runtime/NativeCalleeRegistry.h
    runtime/NativeExecutable.h
    runtime/NativeFunction.h
    runtime/NonLatin1SingleCharacterStringCache.h
    runtime/NullGetterFunction.h
    runtime/NullSetterFunction.h
    runtime/NumberObject.h
    runtime/NumberPrototype.h
    runtime/NumericStrings.h
    runtime/ObjectAdaptiveStructureWatchpoint.h
    runtime/ObjectConstructor.h
    runtime/ObjectInitializationScope.h
    runtime/ObjectPrototype.h
    runtime/Operations.h
    runtime/OperationsInlines.h
    runtime/Options.h
    runtime/OptionsList.h
    runtime/PageCount.h
    runtime/ParseInt.h
    runtime/PinballCompletion.h
    runtime/PrivateFieldPutKind.h
    runtime/PrivateName.h
    runtime/ProfilerSupport.h
    runtime/ProgramExecutable.h
    runtime/PropertyDescriptor.h
    runtime/PropertyName.h
    runtime/PropertyNameArray.h
    runtime/PropertyNameInlines.h
    runtime/PropertyOffset.h
    runtime/PropertySlot.h
    runtime/PropertyStorage.h
    runtime/PropertyTable.h
    runtime/Protect.h
    runtime/PrototypeKey.h
    runtime/ProxyConstructor.h
    runtime/ProxyObject.h
    runtime/PureNaN.h
    runtime/PutDirectIndexMode.h
    runtime/PutPropertySlot.h
    runtime/ReflectObject.h
    runtime/RegExp.h
    runtime/RegExpCache.h
    runtime/RegExpCachedResult.h
    runtime/RegExpGlobalData.h
    runtime/RegExpInlines.h
    runtime/RegExpKey.h
    runtime/RegExpMatchesArray.h
    runtime/RegExpObject.h
    runtime/RegExpSubstringGlobalAtomCache.h
    runtime/ResourceExhaustion.h
    runtime/RuntimeFlags.h
    runtime/RuntimeType.h
    runtime/SamplingCounter.h
    runtime/SamplingProfiler.h
    runtime/ScopedArguments.h
    runtime/ScopedArgumentsTable.h
    runtime/ScopeOffset.h
    runtime/Scribble.h
    runtime/ScriptExecutable.h
    runtime/ScriptFetchParameters.h
    runtime/ScriptFetcher.h
    runtime/SideDataRepository.h
    runtime/SimpleTypedArrayController.h
    runtime/SlowPathFunction.h
    runtime/SmallStrings.h
    runtime/SourceOrigin.h
    runtime/SparseArrayValueMap.h
    runtime/StableSort.h
    runtime/StackAlignment.h
    runtime/StackFrame.h
    runtime/StackManager.h
    runtime/StackManagerInlines.h
    runtime/StopTheWorldCallback.h
    runtime/StringIteratorPrototype.h
    runtime/StringObject.h
    runtime/StringPrototype.h
    runtime/StringReplaceCache.h
    runtime/StringSplitCache.h
    runtime/Structure.h
    runtime/StructureArrayStorageInlines.h
    runtime/StructureCache.h
    runtime/StructureChain.h
    runtime/StructureCreateInlines.h
    runtime/StructureID.h
    runtime/StructureInlines.h
    runtime/StructureInlinesLight.h
    runtime/StructureRareData.h
    runtime/StructureRareDataInlines.h
    runtime/StructureTransitionTable.h
    runtime/StructuredCloneTags.h
    runtime/SubspaceAccess.h
    runtime/Symbol.h
    runtime/SymbolConstructor.h
    runtime/SymbolObject.h
    runtime/SymbolPrototype.h
    runtime/SymbolTable.h
    runtime/SymbolTableOrScopeDepth.h
    runtime/SyntheticModuleRecord.h
    runtime/TemplateObjectDescriptor.h
    runtime/TemporalCalendar.h
    runtime/TemporalDuration.h
    runtime/TemporalDurationConstructor.h
    runtime/TemporalDurationPrototype.h
    runtime/TemporalInstant.h
    runtime/TemporalInstantConstructor.h
    runtime/TemporalInstantPrototype.h
    runtime/TemporalNow.h
    runtime/TemporalObject.h
    runtime/TemporalPlainDate.h
    runtime/TemporalPlainDateConstructor.h
    runtime/TemporalPlainDatePrototype.h
    runtime/TemporalPlainDateTime.h
    runtime/TemporalPlainDateTimeConstructor.h
    runtime/TemporalPlainDateTimePrototype.h
    runtime/TemporalPlainMonthDay.h
    runtime/TemporalPlainMonthDayConstructor.h
    runtime/TemporalPlainMonthDayPrototype.h
    runtime/TemporalPlainTime.h
    runtime/TemporalPlainTimeConstructor.h
    runtime/TemporalPlainTimePrototype.h
    runtime/TemporalPlainYearMonth.h
    runtime/TemporalPlainYearMonthConstructor.h
    runtime/TemporalPlainYearMonthPrototype.h
    runtime/TemporalZonedDateTime.h
    runtime/TemporalZonedDateTimeConstructor.h
    runtime/TemporalZonedDateTimePrototype.h
    runtime/TestRunnerUtils.h
    runtime/ThrowScope.h
    runtime/ToNativeFromValue.h
    runtime/TypeError.h
    runtime/TypeInfoBlob.h
    runtime/TypeLocationCache.h
    runtime/TypeProfiler.h
    runtime/TypeProfilerLog.h
    runtime/TypedArrayAdaptersForwardDeclarations.h
    runtime/TypedArrayAdaptors.h
    runtime/TypedArrayController.h
    runtime/TypedArrayInlines.h
    runtime/TypedArrayType.h
    runtime/TypedArrays.h
    runtime/TypeofType.h
    runtime/TypeSet.h
    runtime/UGPRPair.h
    runtime/Uint16Array.h
    runtime/Uint32Array.h
    runtime/Uint8Array.h
    runtime/Uint8ClampedArray.h
    runtime/VarOffset.h
    runtime/VM.h
    runtime/VMEntryScope.h
    runtime/VMEntryScopeInlines.h
    runtime/VMInlines.h
    runtime/VMManager.h
    runtime/VMThreadContext.h
    runtime/VMTraps.h
    runtime/VMTrapsInlines.h
    runtime/WaiterListManager.h
    runtime/Watchdog.h
    runtime/WeakGCHashTable.h
    runtime/WeakGCMap.h
    runtime/WeakGCMapInlines.h
    runtime/WeakGCSet.h
    runtime/WeakGCSetInlines.h
    runtime/WeakSetConstructor.h
    runtime/WeakSetPrototype.h
    runtime/WriteBarrier.h
    runtime/WriteBarrierInlines.h

    runtime/temporal/core/CalendarArithmetic.h
    runtime/temporal/core/CalendarFields.h
    runtime/temporal/core/CalendarICUBridge.h
    runtime/temporal/core/DurationArithmetic.h
    runtime/temporal/core/ISOArithmetic.h
    runtime/temporal/core/InstantCore.h
    runtime/temporal/core/PlainDateTimeCore.h
    runtime/temporal/core/Rounding.h
    runtime/temporal/core/TemporalCoreTypes.h
    runtime/temporal/core/TemporalEnums.h
    runtime/temporal/core/TimeZoneICUBridge.h
    runtime/temporal/core/ZonedDateTimeCore.h

    tools/Integrity.h
    tools/IntegrityInlines.h
    tools/LLVMProfiling.h
    tools/SourceProfiler.h

    wasm/WasmAddressType.h
    wasm/WasmBaselineData.h
    wasm/WasmBranchHints.h
    wasm/WasmCallProfile.h
    wasm/WasmCallee.h
    wasm/WasmCalleeGroup.h
    wasm/WasmCallingConvention.h
    wasm/WasmCapabilities.h
    wasm/WasmCompilationMode.h
    wasm/WasmContext.h
    wasm/WasmCreationMode.h
    wasm/WasmExceptionType.h
    wasm/WasmFaultSignalHandler.h
    wasm/WasmFormat.h
    wasm/WasmFunctionIPIntMetadataGenerator.h
    wasm/WasmGlobal.h
    wasm/WasmHandlerInfo.h
    wasm/WasmIPIntGenerator.h
    wasm/WasmIPIntTierUpCounter.h
    wasm/WasmIndexOrName.h
    wasm/WasmInstanceAnchor.h
    wasm/WasmJS.h
    wasm/WasmLimits.h
    wasm/WasmMemory.h
    wasm/WasmMemoryInformation.h
    wasm/WasmModule.h
    wasm/WasmModuleInformation.h
    wasm/WasmName.h
    wasm/WasmNameSection.h
    wasm/WasmOSREntryData.h
    wasm/WasmOpcodeOrigin.h
    wasm/WasmParser.h
    wasm/WasmPlan.h
    wasm/WasmSIMDOpcodes.h
    wasm/WasmSections.h
    wasm/WasmSIMDOpcodes.h
    wasm/WasmStreamingCompiler.h
    wasm/WasmStreamingParser.h
    wasm/WasmTable.h
    wasm/WasmThunks.h
    wasm/WasmTierUpCount.h
    wasm/WasmTypeDefinition.h
    wasm/WasmTypeDefinitionInlines.h
    wasm/WasmValueLocation.h

    wasm/debugger/WasmBreakpointManager.h
    wasm/debugger/WasmDebugServer.h
    wasm/debugger/WasmDebugServerUtilities.h
    wasm/debugger/WasmExecutionHandler.h
    wasm/debugger/WasmGDBPacketParser.h
    wasm/debugger/WasmMemoryHandler.h
    wasm/debugger/WasmModuleDebugInfo.h
    wasm/debugger/WasmModuleManager.h
    wasm/debugger/WasmQueryHandler.h
    wasm/debugger/WasmVirtualAddress.h

    wasm/js/JSWebAssembly.h
    wasm/js/JSWebAssemblyGlobal.h
    wasm/js/JSWebAssemblyInstance.h
    wasm/js/JSWebAssemblyLinkError.h
    wasm/js/JSWebAssemblyMemory.h
    wasm/js/JSWebAssemblyModule.h
    wasm/js/JSWebAssemblyStreamingContext.h
    wasm/js/JSWebAssemblySuspendingWrapper.h
    wasm/js/WebAssemblyPromising.h
    wasm/js/WebAssemblySuspending.h
    wasm/js/JSWebAssemblyTable.h
    wasm/js/WebAssemblyBuiltin.h
    wasm/js/WebAssemblyCompileOptions.h
    wasm/js/WebAssemblyFunction.h
    wasm/js/WebAssemblyFunctionBase.h
    wasm/js/WebAssemblyGCStructure.h
    wasm/js/WebAssemblyLinkErrorConstructor.h
    wasm/js/WebAssemblyLinkErrorPrototype.h
    wasm/js/WebAssemblyModuleRecord.h
    wasm/js/WebAssemblySuspendingConstructor.h
    wasm/js/WebAssemblySuspendingPrototype.h
    wasm/js/WebAssemblyWrapperFunction.h

    yarr/RegularExpression.h
    yarr/Yarr.h
    yarr/YarrErrorCode.h
    yarr/YarrFlags.h
    yarr/YarrInterpreter.h
    yarr/YarrJIT.h
    yarr/YarrMatchingContextHolder.h
    yarr/YarrParser.h
    yarr/YarrPattern.h
    yarr/YarrUnicodeProperties.h
)

if (USE_INSPECTOR_SOCKET_SERVER)
    list(APPEND JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS
        API/JSRemoteInspectorServer.h
    )
endif ()

if (ENABLE_JAVASCRIPTCORE_TOOLS)
    list(APPEND JavaScriptCore_PRIVATE_INCLUDE_DIRECTORIES
        "${JAVASCRIPTCORE_DIR}/corpse"
    )
    list(APPEND JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS
        corpse/CorpseAddress.h
        corpse/CorpseByteParser.h
        corpse/CorpseClient.h
        corpse/CorpseError.h
        corpse/CorpseExportsTrie.h
        corpse/CorpseMemory.h
        corpse/CorpseMemoryPtr.h
        corpse/CorpseMemorySpan.h
        corpse/CorpseProcess.h
        corpse/CorpseRegion.h
        corpse/CorpseSnapshot.h
        corpse/CorpseSymbol.h
        corpse/CorpseTaskHandle.h
        corpse/CorpseThread.h
    )
endif ()

# GENERATOR 1-B: particular LUT creator (for 1 file only)
GENERATE_HASH_LUT(${CMAKE_CURRENT_SOURCE_DIR}/parser/Keywords.table ${JavaScriptCore_DERIVED_SOURCES_DIR}/Lexer.lut.h)

file(MAKE_DIRECTORY ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr)

#GENERATOR: "RegExpJitTables.h": tables used by Yarr
add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/RegExpJitTables.h
    MAIN_DEPENDENCY ${CMAKE_CURRENT_SOURCE_DIR}/yarr/create_regex_tables
    COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/yarr/create_regex_tables ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/RegExpJitTables.h
    VERBATIM)
list(APPEND JavaScriptCore_HEADERS ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/RegExpJitTables.h)
WEBKIT_ADD_SOURCE_DEPENDENCIES(${CMAKE_CURRENT_SOURCE_DIR}/yarr/YarrPattern.cpp ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/RegExpJitTables.h)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/LexerUnicodePropertyTables.h
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/parser/generateLexerUnicodePropertyTables.py
    DEPENDS ${JAVASCRIPTCORE_DIR}/ucd/UnicodeData.txt
    COMMAND ${PYTHON_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/parser/generateLexerUnicodePropertyTables.py ${JAVASCRIPTCORE_DIR}/ucd/UnicodeData.txt ${JavaScriptCore_DERIVED_SOURCES_DIR}/LexerUnicodePropertyTables.h
    VERBATIM)
list(APPEND JavaScriptCore_HEADERS ${JavaScriptCore_DERIVED_SOURCES_DIR}/LexerUnicodePropertyTables.h)
WEBKIT_ADD_SOURCE_DEPENDENCIES(${CMAKE_CURRENT_SOURCE_DIR}/parser/Lexer.cpp ${JavaScriptCore_DERIVED_SOURCES_DIR}/LexerUnicodePropertyTables.h)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/UnicodePatternTables.h
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/yarr/generateYarrUnicodePropertyTables.py
    DEPENDS ${JAVASCRIPTCORE_DIR}/yarr/hasher.py ${JAVASCRIPTCORE_DIR}/ucd/DerivedBinaryProperties.txt ${JAVASCRIPTCORE_DIR}/ucd/DerivedCoreProperties.txt ${JAVASCRIPTCORE_DIR}/ucd/DerivedNormalizationProps.txt ${JAVASCRIPTCORE_DIR}/ucd/PropList.txt ${JAVASCRIPTCORE_DIR}/ucd/PropertyAliases.txt ${JAVASCRIPTCORE_DIR}/ucd/PropertyValueAliases.txt ${JAVASCRIPTCORE_DIR}/ucd/ScriptExtensions.txt ${JAVASCRIPTCORE_DIR}/ucd/Scripts.txt ${JAVASCRIPTCORE_DIR}/ucd/UnicodeData.txt ${JAVASCRIPTCORE_DIR}/ucd/emoji-data.txt
    COMMAND ${PYTHON_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/yarr/generateYarrUnicodePropertyTables.py ${JAVASCRIPTCORE_DIR}/ucd ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/UnicodePatternTables.h
    VERBATIM)
list(APPEND JavaScriptCore_HEADERS ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/UnicodePatternTables.h)
WEBKIT_ADD_SOURCE_DEPENDENCIES(${CMAKE_CURRENT_SOURCE_DIR}/yarr/UnicodePatternTables.cpp ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/UnicodePatternTables.h)

add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/YarrCanonicalizeUnicode.cpp
    MAIN_DEPENDENCY ${JAVASCRIPTCORE_DIR}/yarr/generateYarrCanonicalizeUnicode
    DEPENDS ${JAVASCRIPTCORE_DIR}/ucd/CaseFolding.txt
    COMMAND ${PYTHON_EXECUTABLE} ${JAVASCRIPTCORE_DIR}/yarr/generateYarrCanonicalizeUnicode ${JAVASCRIPTCORE_DIR}/ucd/CaseFolding.txt ${JavaScriptCore_DERIVED_SOURCES_DIR}/yarr/YarrCanonicalizeUnicode.cpp
    VERBATIM)

#GENERATOR: "KeywordLookup.h": keyword decision tree used by the lexer
add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/KeywordLookup.h
    MAIN_DEPENDENCY ${CMAKE_CURRENT_SOURCE_DIR}/KeywordLookupGenerator.py
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/parser/Keywords.table
    COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/KeywordLookupGenerator.py ${CMAKE_CURRENT_SOURCE_DIR}/parser/Keywords.table > ${JavaScriptCore_DERIVED_SOURCES_DIR}/KeywordLookup.h
    VERBATIM)
list(APPEND JavaScriptCore_HEADERS ${JavaScriptCore_DERIVED_SOURCES_DIR}/KeywordLookup.h)
WEBKIT_ADD_SOURCE_DEPENDENCIES(${CMAKE_CURRENT_SOURCE_DIR}/parser/Lexer.cpp ${JavaScriptCore_DERIVED_SOURCES_DIR}/KeywordLookup.h)


# Inspector Interfaces

set(JavaScriptCore_INSPECTOR_SCRIPTS_DIR "${JAVASCRIPTCORE_DIR}/inspector/scripts")

set(JavaScriptCore_INSPECTOR_PROTOCOL_SCRIPTS
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/generate-inspector-protocol-bindings.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/cpp_generator.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/cpp_generator_templates.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generate_js_backend_commands.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generate_cpp_backend_dispatcher_header.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generate_cpp_backend_dispatcher_implementation.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generate_cpp_frontend_dispatcher_header.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generate_cpp_frontend_dispatcher_implementation.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generate_cpp_protocol_types_header.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generate_cpp_protocol_types_implementation.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generator.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/generator_templates.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/__init__.py
    ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/codegen/models.py
)

set(JavaScriptCore_INSPECTOR_DOMAINS
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Animation.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Audit.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Browser.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/CPUProfiler.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/CSS.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Canvas.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Console.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/DOM.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/DOMDebugger.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/DOMStorage.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Debugger.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/GenericTypes.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Heap.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/IndexedDB.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Inspector.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/LayerTree.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Memory.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Network.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Page.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Recording.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Runtime.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/ScriptProfiler.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Security.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/ServiceWorker.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Storage.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Target.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Timeline.json
    ${JAVASCRIPTCORE_DIR}/inspector/protocol/Worker.json
)

set(_platform_defines_file_arg)
if (WEBKIT_PLATFORM_FEATURE_DEFINES_FILE)
    set(_platform_defines_file_arg --defines-file ${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE})
endif ()

add_custom_command(
    OUTPUT ${JavaScriptCore_SCRIPTS_DIR}/CombinedDomains.json
    MAIN_DEPENDENCY ${JavaScriptCore_SCRIPTS_DIR}/generate-combined-inspector-json.py
    DEPENDS ${JavaScriptCore_INSPECTOR_DOMAINS} ${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE}
    COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/generate-combined-inspector-json.py ${_platform_defines_file_arg} ${JavaScriptCore_INSPECTOR_DOMAINS} "${FEATURE_DEFINES_WITH_SPACE_SEPARATOR}" > ${JavaScriptCore_SCRIPTS_DIR}/CombinedDomains.json
    VERBATIM)

# Inspector Backend Dispatchers, Frontend Dispatchers, Type Builders
file(MAKE_DIRECTORY ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector)
add_custom_command(
    OUTPUT ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorAlternateBackendDispatchers.h
           ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorBackendDispatchers.cpp
           ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorBackendDispatchers.h
           ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorFrontendDispatchers.cpp
           ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorFrontendDispatchers.h
           ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorProtocolObjects.cpp
           ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorProtocolObjects.h
           ${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector/InspectorBackendCommands.js
    MAIN_DEPENDENCY ${JavaScriptCore_SCRIPTS_DIR}/CombinedDomains.json
    DEPENDS ${JavaScriptCore_INSPECTOR_PROTOCOL_SCRIPTS}
    COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_INSPECTOR_SCRIPTS_DIR}/generate-inspector-protocol-bindings.py --outputDir "${JavaScriptCore_DERIVED_SOURCES_DIR}/inspector" --framework JavaScriptCore ${JavaScriptCore_SCRIPTS_DIR}/CombinedDomains.json
    VERBATIM)

set(JavaScriptCore_INTERFACE_LIBRARIES JavaScriptCore)
if (NOT USE_HEADER_MAPS)
    set(JavaScriptCore_INTERFACE_INCLUDE_DIRECTORIES
        ${JavaScriptCore_FRAMEWORK_HEADERS_DIR}
        ${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS_DIR}
    )
    set(JavaScriptCore_INTERFACE_DEPENDENCIES
        JavaScriptCore_CopyHeaders
        JavaScriptCore_CopyPrivateHeaders
    )
endif ()

WEBKIT_FRAMEWORK_DECLARE(JavaScriptCore)
WEBKIT_INCLUDE_CONFIG_FILES_IF_EXISTS()
WEBKIT_ADD_TARGET_UNSAFE_BUFFER_WARNINGS(JavaScriptCore)

if (COMPILER_IS_GCC_OR_CLANG)
    # Avoid using fused multiply-add instructions since this could give different results
    # for e.g. parseInt depending on the platform and compilation flags.
    if (WTF_CPU_LOONGARCH64)
        WEBKIT_ADD_TARGET_CXX_FLAGS(JavaScriptCore -ffp-contract=off)
    else ()
        WEBKIT_ADD_TARGET_CXX_FLAGS(JavaScriptCore -ffp-contract=off -fno-slp-vectorize)
    endif ()

    # On MIPS we have to explicitly disable madd4, since some versions of gcc still generate
    # such instructions despite -ffp-contract=off
    if (WTF_CPU_MIPS)
        WEBKIT_ADD_TARGET_CXX_FLAGS(JavaScriptCore -mno-madd4)
    endif ()
endif ()

WEBKIT_COPY_FILES(JavaScriptCore_CopyHeaders
    DESTINATION ${JavaScriptCore_HEADERS_DIR}
    FILES ${JavaScriptCore_PUBLIC_FRAMEWORK_HEADERS}
    FLATTENED
)
WEBKIT_SYMLINK_FILES(JavaScriptCore_CopyPrivateHeaders
    DESTINATION ${JavaScriptCore_PRIVATE_HEADERS_DIR}
    FILES ${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS}
    FLATTENED
)
if (APPLE)
    # JavaScriptCore_Private.modulemap's umbrella is PrivateHeaders.
    WEBKIT_ADD_UMBRELLA_INVALIDATION_HEADER(JavaScriptCore_CopyPrivateHeaders
        DESTINATION ${JavaScriptCore_PRIVATE_HEADERS_DIR}
        FILES ${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS}
    )
endif ()

add_dependencies(JavaScriptCore_CopyPrivateHeaders Bytecodes JSCBuiltins JSCWebPreferenceOptions)

target_include_directories(LowLevelInterpreterLib
    PRIVATE "$<TARGET_PROPERTY:JavaScriptCore,INCLUDE_DIRECTORIES>" "${JavaScriptCore_PRIVATE_FRAMEWORK_HEADERS_DIR}/JavaScriptCore")
add_dependencies(LowLevelInterpreterLib Bytecodes JSCBuiltins JSCWebPreferenceOptions)
if (TARGET WTF_CopyHeaders)
    add_dependencies(LowLevelInterpreterLib WTF_CopyHeaders)
endif ()

if (CMAKE_COMPILER_IS_GNUCXX AND GCC_OFFLINEASM_SOURCE_MAP)
    message(STATUS "Enabling asm postprocessing")

    set(LowLevelInterpreter_LAUNCHER "${Ruby_EXECUTABLE} ${JavaScriptCore_SCRIPTS_SOURCES_DIR}/postprocess-asm")
    get_target_property(PROP_RULE_LAUNCH_COMPILE LowLevelInterpreterLib RULE_LAUNCH_COMPILE)
    if (PROP_RULE_LAUNCH_COMPILE)
        set(LowLevelInterpreter_LAUNCHER "${LowLevelInterpreter_LAUNCHER} ${PROP_RULE_LAUNCH_COMPILE}")
    endif ()
    set_property(TARGET LowLevelInterpreterLib
        PROPERTY RULE_LAUNCH_COMPILE "${LowLevelInterpreter_LAUNCHER}")

    # Pass in the filename as a magic preprocessStrong.h:32or directive, so that
    # the wrapper can accurately identify the source file. This is incompatible
    # with LTO.
    set_source_files_properties("llint/LowLevelInterpreter.cpp"
        PROPERTIES
        COMPILE_DEFINITIONS "POSTPROCESS_ASM=llint/LowLevelInterpreter.cpp"
        COMPILE_OPTIONS "-fno-lto")
endif ()

if (COMPILER_IS_GCC_OR_CLANG AND CMAKE_BUILD_TYPE STREQUAL "Debug")
   # Make IPInt instruction sizes small.
   set_source_files_properties("llint/LowLevelInterpreter.cpp" PROPERTIES COMPILE_OPTIONS "-O")
endif ()

# Windows ARM64: Disable unwind tables to work around LLVM bug #47432
# (alignment directives in inline asm break SEH unwind info calculation)
if (WIN32 AND WTF_CPU_ARM64)
    target_compile_options(LowLevelInterpreterLib PRIVATE /clang:-fno-unwind-tables)

    # Also disable for other files with alignment directives in inline asm
    set_source_files_properties(
        assembler/MacroAssemblerARM64.cpp
        jit/ThunkGenerators.cpp
        PROPERTIES COMPILE_FLAGS "/clang:-fno-unwind-tables"
    )
endif ()

# When building JavaScriptCore as an object library, we need to make sure the
# lowlevelinterpreter lib objects get propogated.
if (${JavaScriptCore_LIBRARY_TYPE} STREQUAL "OBJECT")
    list(APPEND JavaScriptCore_PRIVATE_LIBRARIES $<TARGET_OBJECTS:LowLevelInterpreterLib>)
else ()
    list(APPEND JavaScriptCore_PRIVATE_LIBRARIES LowLevelInterpreterLib)
endif ()

WEBKIT_COMPUTE_SOURCES(JavaScriptCore)

WEBKIT_DEFINE_SUBTARGET_WITH_PREFIX(JavaScriptCore JavaScriptCoreJIT
    PREFIX JavaScriptCoreJITPrefix.h
    PREFIX_LANGUAGES CXX
    DIRS jit dfg ftl bytecode bytecompiler llint lol tools)

WEBKIT_FRAMEWORK(JavaScriptCore)

if (USE_APPLE_INTERNAL_SDK)
    WEBKIT_TARGET_USE_PGO(JavaScriptCore PROFILE JavaScriptCore)
endif ()

WEBKIT_ADD_PREFIX_HEADER(JavaScriptCore JavaScriptCorePrefix.h PREFIX_LANGUAGES CXX)

if (NOT "${PORT}" STREQUAL "Cocoa")
    if (${JavaScriptCore_LIBRARY_TYPE} STREQUAL "SHARED")
        WEBKIT_POPULATE_LIBRARY_VERSION(JAVASCRIPTCORE)
        set_target_properties(JavaScriptCore PROPERTIES VERSION ${JAVASCRIPTCORE_VERSION} SOVERSION ${JAVASCRIPTCORE_VERSION_MAJOR})
        install(TARGETS JavaScriptCore DESTINATION "${LIB_INSTALL_DIR}")
    endif ()
endif ()

# Force staging of shared scripts, even if they aren't directly used to build JavaScriptCore.

add_custom_target(JavaScriptCoreSharedScripts DEPENDS ${JavaScriptCore_SCRIPTS})
add_dependencies(JavaScriptCore JavaScriptCoreSharedScripts ${JavaScriptCore_EXTRA_DEPENDENCIES})
add_dependencies(JavaScriptCoreSharedScripts JSCBuiltins)

if (ENABLE_JAVASCRIPTCORE_TOOLS)
    # The corpse code is part of JavaScriptCoreTools, which ships as a static library used
    # only by tools for assisting in the development of JavaScriptCore and WebKit. This code
    # is not needed for JavaScriptCore and WebKit functionality as a browser engine.
    add_subdirectory(corpse)
endif ()

if (ENABLE_JAVASCRIPT_SHELL)
    add_subdirectory(shell)
endif ()
