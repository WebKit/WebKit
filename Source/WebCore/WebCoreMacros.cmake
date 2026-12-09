macro(MAKE_HASH_TOOLS _source)
    get_filename_component(_name ${_source} NAME_WE)

    if (${_source} STREQUAL "DocTypeStrings")
        set(_hash_tools_h "${WebCore_DERIVED_SOURCES_DIR}/HashTools.h")
    else ()
        set(_hash_tools_h "")
    endif ()

    add_custom_command(
        OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/${_name}.cpp ${_hash_tools_h}
        MAIN_DEPENDENCY ${_source}.gperf
        COMMAND ${PERL_EXECUTABLE} ${WEBCORE_DIR}/make-hash-tools.pl ${WebCore_DERIVED_SOURCES_DIR} ${_source}.gperf ${GPERF_EXECUTABLE}
        VERBATIM)

    unset(_name)
    unset(_hash_tools_h)
endmacro()


macro(MAKE_JS_FILE_ARRAYS _output_cpp _output_h _namespace _scripts _scripts_dependencies)
    add_custom_command(
        OUTPUT ${_output_h} ${_output_cpp}
        DEPENDS ${JavaScriptCore_SCRIPTS_DIR}/make-js-file-arrays.py ${${_scripts}}
        COMMAND ${PYTHON_EXECUTABLE} ${JavaScriptCore_SCRIPTS_DIR}/make-js-file-arrays.py --fail-if-non-ascii -n ${_namespace} ${_output_h} ${_output_cpp} ${${_scripts}}
        VERBATIM)
    WEBKIT_ADD_SOURCE_DEPENDENCIES(${${_scripts_dependencies}} ${_output_h} ${_output_cpp})
endmacro()


option(SHOW_BINDINGS_GENERATION_PROGRESS "Show progress of generating bindings (not with Ninja, which buffers the output)" OFF)

# Helper macro which wraps generate-bindings-all.pl script.
#   target is a new target name to be added
#   OUTPUT_SOURCE is a list name which will contain generated sources.(eg. WebCore_SOURCES)
#   INPUT_FILES are IDL files to generate.
#   SUPPLEMENTAL_IDL_FILES are partial/mixin IDL files. The generator emits
#       stub JS*.cpp/.h for each, which we declare as BYPRODUCTS so the build
#       system knows they exist, but we do not add them to OUTPUT_SOURCE
#       since the stubs contain no code.
#   PP_INPUT_FILES are IDL files to preprocess.
#   BASE_DIR is base directory where script is called.
#   INCLUDED_FILES are additional IDL files that can be imported by the generator.
#   FEATURES is a value of --defines argument.
#   DESTINATION is a value of --outputDir argument.
#   GENERATOR is a value of --generator argument.
#   SUPPLEMENTAL_DEPFILE is a value of --supplementalDependencyFile. (optional)
#   PP_EXTRA_OUTPUT is extra outputs of preprocess-idls.pl. (optional)
#   PP_EXTRA_ARGS is extra arguments for preprocess-idls.pl. (optional)
#   EXTRA_OUTPUT is extra source files emitted by the bindings generator that
#       aren't derived from a single IDL via the JS<name>.cpp/.h convention
#       (e.g. JSDOMWindowConstructorAttributes.cpp, the sibling translation
#       unit emitted for any interface tagged [StandaloneConstructorAttributes]
#       in IDL). Declared as BYPRODUCTS so ninja knows the custom command
#       produces them; callers add the file to their source list via
#       Sources.txt (the unified-source machinery) like any other compiled
#       .cpp. CMake passes --ignoreStandaloneConstructorAttributes so the file
#       is emitted as an empty TU here, since jumbo bundles negate the split's
#       parallelism win.
function(GENERATE_BINDINGS target)
    set(options)
    set(oneValueArgs OUTPUT_SOURCE BASE_DIR FEATURES DESTINATION GENERATOR SUPPLEMENTAL_DEPFILE INSPECTOR_NATIVE_FUNCTION_PARAMETERS_FILE)
    set(multiValueArgs INPUT_FILES SUPPLEMENTAL_IDL_FILES PP_INPUT_FILES INCLUDED_FILES PP_EXTRA_OUTPUT PP_EXTRA_ARGS EXTRA_OUTPUT)
    cmake_parse_arguments(arg "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})
    set(binding_generator ${WEBCORE_DIR}/bindings/scripts/generate-bindings-all.pl)
    set(idl_attributes_file ${WEBCORE_DIR}/bindings/scripts/IDLAttributes.json)
    set(idl_files_list ${CMAKE_CURRENT_BINARY_DIR}/idl_files_${target}.tmp)
    set(pp_idl_files_list ${CMAKE_CURRENT_BINARY_DIR}/pp_idl_files_${target}.tmp)
    set(included_idl_files_list ${CMAKE_CURRENT_BINARY_DIR}/included_idl_files_${target}.tmp)
    set(_supplemental_dependency)

    # Absolutize inputs once. These feed both the file lists handed to the
    # generator and the custom command DEPENDS below: relative DEPENDS force
    # CMake's O(N^2) linear output-to-source search during generation, and with
    # ~1000 IDLs that dominates the configure's generate step.
    set(_abs_input_files)
    foreach (f ${arg_INPUT_FILES})
        if (NOT IS_ABSOLUTE ${f})
            set(f ${CMAKE_CURRENT_SOURCE_DIR}/${f})
        endif ()
        list(APPEND _abs_input_files ${f})
    endforeach ()
    set(_abs_supplemental_files)
    foreach (f ${arg_SUPPLEMENTAL_IDL_FILES})
        if (NOT IS_ABSOLUTE ${f})
            set(f ${CMAKE_CURRENT_SOURCE_DIR}/${f})
        endif ()
        list(APPEND _abs_supplemental_files ${f})
    endforeach ()
    set(_abs_pp_input_files)
    foreach (f ${arg_PP_INPUT_FILES})
        if (NOT IS_ABSOLUTE ${f})
            set(f ${CMAKE_CURRENT_SOURCE_DIR}/${f})
        endif ()
        list(APPEND _abs_pp_input_files ${f})
    endforeach ()
    set(_abs_included_files)
    foreach (f ${arg_INCLUDED_FILES})
        if (NOT IS_ABSOLUTE ${f})
            set(f ${CMAKE_CURRENT_SOURCE_DIR}/${f})
        endif ()
        list(APPEND _abs_included_files ${f})
    endforeach ()

    set(content)
    foreach (f ${_abs_input_files} ${_abs_supplemental_files})
        set(content "${content}${f}\n")
    endforeach ()
    file(CONFIGURE OUTPUT ${idl_files_list} CONTENT "@content@" @ONLY)

    set(pp_content)
    foreach (f ${_abs_pp_input_files})
        set(pp_content "${pp_content}${f}\n")
    endforeach ()
    file(CONFIGURE OUTPUT ${pp_idl_files_list} CONTENT "@pp_content@" @ONLY)

    set(include_content)
    foreach (f ${_abs_input_files} ${_abs_supplemental_files} ${_abs_included_files})
        set(include_content "${include_content}${f}\n")
    endforeach ()
    file(CONFIGURE OUTPUT ${included_idl_files_list} CONTENT "@include_content@" @ONLY)

    set(args
        --defines ${arg_FEATURES}
        --generator ${arg_GENERATOR}
        --outputDir ${arg_DESTINATION}
        --idlFilesList ${idl_files_list}
        --idlFileNamesList ${included_idl_files_list}
        --ppIDLFilesList ${pp_idl_files_list}
        --idlAttributesFile ${idl_attributes_file}
        --ignoreStandaloneConstructorAttributes
    )
    if (WEBKIT_PLATFORM_FEATURE_DEFINES_FILE)
        list(APPEND args --defines-file ${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE})
    endif ()
    if (arg_SUPPLEMENTAL_DEPFILE)
        list(APPEND args --supplementalDependencyFile ${arg_SUPPLEMENTAL_DEPFILE})
    endif ()
    ProcessorCount(PROCESSOR_COUNT)
    if (PROCESSOR_COUNT)
        list(APPEND args --numOfJobs ${PROCESSOR_COUNT})
    endif ()
    foreach (i IN LISTS arg_PP_EXTRA_OUTPUT)
        list(APPEND args --ppExtraOutput ${i})
    endforeach ()
    foreach (i IN LISTS arg_PP_EXTRA_ARGS)
        list(APPEND args --ppExtraArgs ${i})
    endforeach ()

    set(common_generator_dependencies
        ${WEBCORE_DIR}/bindings/scripts/generate-bindings.pl
        # generate-bindings-all.pl reruns preprocess-idls.pl when it changes (DOMIsoSubspaces.h and the other preprocess outputs).
        ${WEBCORE_DIR}/bindings/scripts/preprocess-idls.pl
        ${SCRIPTS_BINDINGS}
        # Changing enabled features should trigger recompiling all IDL files
        # because some of them use #if.
        ${CMAKE_BINARY_DIR}/cmakeconfig.h
        # Settings can be removed also which requires regeneration.
        ${WTF_WEB_PREFERENCES}
    )
    if (WEBKIT_PLATFORM_FEATURE_DEFINES_FILE)
        list(APPEND common_generator_dependencies ${WEBKIT_PLATFORM_FEATURE_DEFINES_FILE})
    endif ()
    if (EXISTS ${WEBCORE_DIR}/bindings/scripts/CodeGenerator${arg_GENERATOR}.pm)
        list(APPEND common_generator_dependencies ${WEBCORE_DIR}/bindings/scripts/CodeGenerator${arg_GENERATOR}.pm)
    endif ()
    if (EXISTS ${arg_BASE_DIR}/CodeGenerator${arg_GENERATOR}.pm)
        list(APPEND common_generator_dependencies ${arg_BASE_DIR}/CodeGenerator${arg_GENERATOR}.pm)
    endif ()
    foreach (i IN LISTS common_generator_dependencies)
        list(APPEND args --generatorDependency ${i})
    endforeach ()

    set(gen_sources)
    set(gen_headers)
    foreach (_file ${arg_INPUT_FILES})
        get_filename_component(_name ${_file} NAME_WE)
        list(APPEND gen_sources ${arg_DESTINATION}/JS${_name}.cpp)
        list(APPEND gen_headers ${arg_DESTINATION}/JS${_name}.h)
    endforeach ()

    set(supplemental_stubs)
    foreach (_file ${arg_SUPPLEMENTAL_IDL_FILES})
        get_filename_component(_name ${_file} NAME_WE)
        list(APPEND supplemental_stubs ${arg_DESTINATION}/JS${_name}.cpp ${arg_DESTINATION}/JS${_name}.h)
    endforeach ()

    set(${arg_OUTPUT_SOURCE} ${${arg_OUTPUT_SOURCE}} ${gen_sources} PARENT_SCOPE)
    if (SHOW_BINDINGS_GENERATION_PROGRESS AND NOT CMAKE_GENERATOR MATCHES "Ninja")
        list(APPEND args --showProgress)
    endif ()

    # Use a stamp file so the build system only runs the generator when inputs
    # actually change, instead of on every build (add_custom_target is always
    # considered out of date).
    set(_stamp_file ${arg_DESTINATION}/${target}.stamp)

    set(_byproducts ${gen_sources} ${gen_headers} ${supplemental_stubs})
    if (arg_PP_EXTRA_OUTPUT)
        list(APPEND _byproducts ${arg_PP_EXTRA_OUTPUT})
    endif ()
    if (arg_EXTRA_OUTPUT)
        list(APPEND _byproducts ${arg_EXTRA_OUTPUT})
    endif ()
    if (arg_SUPPLEMENTAL_DEPFILE)
        list(APPEND _byproducts ${arg_SUPPLEMENTAL_DEPFILE})
    endif ()

    add_custom_command(
        OUTPUT ${_stamp_file}
        COMMAND ${PERL_EXECUTABLE} ${binding_generator} ${args}
        COMMAND ${CMAKE_COMMAND} -E touch ${_stamp_file}
        DEPENDS
            ${_abs_input_files}
            ${_abs_supplemental_files}
            ${_abs_pp_input_files}
            ${common_generator_dependencies}
            ${binding_generator}
            ${idl_attributes_file}
        WORKING_DIRECTORY ${arg_BASE_DIR}
        COMMENT "Generate bindings (${target})"
        VERBATIM
        BYPRODUCTS ${_byproducts})
    add_custom_target(${target} DEPENDS ${_stamp_file})

    if (arg_INSPECTOR_NATIVE_FUNCTION_PARAMETERS_FILE)
        add_custom_command(
            OUTPUT ${arg_INSPECTOR_NATIVE_FUNCTION_PARAMETERS_FILE}
            COMMAND ${PERL_EXECUTABLE} ${WEBCORE_DIR}/bindings/scripts/combine-inspector-native-function-parameters.pl --idlFilesList ${included_idl_files_list} --output ${arg_INSPECTOR_NATIVE_FUNCTION_PARAMETERS_FILE}
            DEPENDS
                ${_stamp_file}
                ${WEBCORE_DIR}/bindings/scripts/combine-inspector-native-function-parameters.pl
                ${included_idl_files_list}
            WORKING_DIRECTORY ${arg_BASE_DIR}
            COMMENT "Combine Web Inspector native function parameters (${target})"
            VERBATIM)
        add_custom_target(${target}-inspector-native-function-parameters DEPENDS ${arg_INSPECTOR_NATIVE_FUNCTION_PARAMETERS_FILE})
    endif ()
endfunction()


macro(GENERATE_FONT_NAMES _infile)
    set(NAMES_GENERATOR ${WEBCORE_DIR}/dom/make_names.pl)
    set(_arguments  --fonts ${_infile})
    set(_outputfiles ${WebCore_DERIVED_SOURCES_DIR}/WebKitFontFamilyNames.cpp ${WebCore_DERIVED_SOURCES_DIR}/WebKitFontFamilyNames.h)

    add_custom_command(
        OUTPUT  ${_outputfiles}
        MAIN_DEPENDENCY ${_infile}
        DEPENDS ${NAMES_GENERATOR} ${SCRIPTS_BINDINGS}
        COMMAND ${PERL_EXECUTABLE} ${NAMES_GENERATOR} --outputDir ${WebCore_DERIVED_SOURCES_DIR} ${_arguments}
        VERBATIM)
endmacro()


macro(GENERATE_EVENT_FACTORY _infile _namespace)
    set(NAMES_GENERATOR ${WEBCORE_DIR}/dom/make_event_factory.pl)
    set(_outputfiles ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}Interfaces.h ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}Factory.cpp)

    add_custom_command(
        OUTPUT  ${_outputfiles}
        MAIN_DEPENDENCY ${_infile}
        DEPENDS ${NAMES_GENERATOR} ${SCRIPTS_BINDINGS}
        COMMAND ${PERL_EXECUTABLE} ${NAMES_GENERATOR} --input ${_infile} --outputDir ${WebCore_DERIVED_SOURCES_DIR}
        VERBATIM)
endmacro()


macro(GENERATE_EVENT_NAMES _infile)
    set(NAMES_GENERATOR ${WEBCORE_DIR}/dom/make-event-names.py)
    set(_outputfiles ${WebCore_DERIVED_SOURCES_DIR}/EventNames.h ${WebCore_DERIVED_SOURCES_DIR}/EventNames.cpp)

    add_custom_command(
        OUTPUT  ${_outputfiles}
        MAIN_DEPENDENCY ${_infile}
        DEPENDS ${NAMES_GENERATOR} ${SCRIPTS_BINDINGS}
        WORKING_DIRECTORY ${WebCore_DERIVED_SOURCES_DIR}
        COMMAND ${PYTHON_EXECUTABLE} ${NAMES_GENERATOR} --event-names ${_infile}
        VERBATIM)
endmacro()


function(GENERATE_DOM_NAMES _namespace _attrs)
    if (ARGN)
        list(GET ARGN 0 _elements)
        list(REMOVE_AT ARGN 0)
    endif ()
    set(NAMES_GENERATOR ${WEBCORE_DIR}/dom/make_names.pl)
    set(_arguments  --attrs ${_attrs})
    set(_outputfiles ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}Names.cpp ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}Names.h)

    if (_elements)
        set(_arguments "${_arguments}" --elements ${_elements} --factory --wrapperFactory)
        set(_outputfiles "${_outputfiles}" ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}ElementFactory.cpp ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}ElementFactory.h ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}ElementTypeHelpers.h ${WebCore_DERIVED_SOURCES_DIR}/JS${_namespace}ElementWrapperFactory.cpp ${WebCore_DERIVED_SOURCES_DIR}/JS${_namespace}ElementWrapperFactory.h)
    endif ()

    if (_namespace IN_LIST WebCore_SWIFT_DOM_NAMES)
        list(APPEND _arguments --swift)
        list(APPEND _outputfiles ${WebCore_DERIVED_SOURCES_DIR}/${_namespace}Names.swift)
    endif ()

    add_custom_command(
        OUTPUT  ${_outputfiles}
        DEPENDS ${NAMES_GENERATOR} ${SCRIPTS_BINDINGS} ${_attrs} ${_elements}
        COMMAND ${PERL_EXECUTABLE} ${NAMES_GENERATOR} --outputDir ${WebCore_DERIVED_SOURCES_DIR} ${_arguments} ${_additionArguments}
        VERBATIM)
endfunction()


function(GENERATE_DOM_NAME_ENUM _enum)
    add_custom_command(
        OUTPUT ${WebCore_DERIVED_SOURCES_DIR}/${_enum}.cpp ${WebCore_DERIVED_SOURCES_DIR}/${_enum}.h
        DEPENDS ${WEBCORE_DIR}/html/HTMLTagNames.in ${WEBCORE_DIR}/svg/svgtags.in ${WEBCORE_DIR}/mathml/mathtags.in ${WEBCORE_DIR}/html/HTMLAttributeNames.in ${WEBCORE_DIR}/mathml/mathattrs.in ${WEBCORE_DIR}/svg/svgattrs.in ${WEBCORE_DIR}/svg/xlinkattrs.in ${WEBCORE_DIR}/xml/xmlattrs.in ${WEBCORE_DIR}/xml/xmlnsattrs.in ${WEBCORE_DIR}/dom/make_names.pl  ${SCRIPTS_BINDINGS}
        COMMAND ${PERL_EXECUTABLE} ${WEBCORE_DIR}/dom/make_names.pl --outputDir ${WebCore_DERIVED_SOURCES_DIR} --enum ${_enum} --elements ${WEBCORE_DIR}/html/HTMLTagNames.in --elements ${WEBCORE_DIR}/svg/svgtags.in --elements ${WEBCORE_DIR}/mathml/mathtags.in --attrs ${WEBCORE_DIR}/html/HTMLAttributeNames.in --attrs ${WEBCORE_DIR}/mathml/mathattrs.in --attrs ${WEBCORE_DIR}/svg/svgattrs.in --attrs ${WEBCORE_DIR}/svg/xlinkattrs.in --attrs ${WEBCORE_DIR}/xml/xmlattrs.in --attrs ${WEBCORE_DIR}/xml/xmlnsattrs.in
        VERBATIM)
endfunction()
