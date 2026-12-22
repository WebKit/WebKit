# Copyright 2024 Google LLC
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are met:
#
# 1. Redistributions of source code must retain the above copyright notice, this
#    list of conditions and the following disclaimer.
#
# 2. Redistributions in binary form must reproduce the above copyright notice,
#    this list of conditions and the following disclaimer in the documentation
#    and/or other materials provided with the distribution.
#
# 3. Neither the name of the copyright holder nor the names of its
#    contributors may be used to endorse or promote products derived from
#    this software without specific prior written permission.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
# AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
# FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

# Build wgslc.
# For simplicity, build it as a monolithic executable.

# Target 'wgsl-types' generates TypeDeclarations.h, TypeOverloads.h, and TypeOverloads.swift in the build tree.
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.h
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.h
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.swift
    COMMAND ${Ruby_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/generator/main.rb
        ${CMAKE_CURRENT_SOURCE_DIR}/TypeDeclarations.rb
        ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.h
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.h
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.swift
    DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/generator/main.rb
        ${CMAKE_CURRENT_SOURCE_DIR}/TypeDeclarations.rb
    )
add_custom_target(wgsl-types
    ALL
    DEPENDS
        ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.h
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.h
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.swift)

list(APPEND WGSLCore_UNIFIED_SOURCE_LIST_FILES
    "Sources.txt"
)

set(wgslc_HEADERS
    AliasAnalysis.h
    API.h
    AttributeValidator.h
    BoundsCheck.h
    CallGraph.h
    CompilationMessage.h
    CompilationScope.h
    ConstantFunctions.h
    ConstantValue.h
    Constraints.h
    ContextProvider.h
    ContextProviderInlines.h
    EntryPointRewriter.h
    EvaluationOrderRewriter.h
    GlobalSorting.h
    GlobalVariableRewriter.h
    Lexer.h
    MangleNames.h
    Overload.h
    Parser.h
    ParserPrivate.h
    PhaseTimer.h
    PointerRewriter.h
    SourceSpan.h
    Token.h
    TypeCheck.h
    TypeStore.h
    Types.h
    UniformityAnalysis.h
    VisibilityValidator.h
    WGSL.h
    WGSLEnums.h
    WGSLShaderModule.h
    WGSLSwiftBridge.h
    config.h

    AST/AST.h
    AST/ASTAbstractFloatLiteral.h
    AST/ASTAbstractIntegerLiteral.h
    AST/ASTAlignAttribute.h
    AST/ASTArrayTypeExpression.h
    AST/ASTAssignmentStatement.h
    AST/ASTAttribute.h
    AST/ASTBinaryExpression.h
    AST/ASTBindingAttribute.h
    AST/ASTBlendSrcAttribute.h
    AST/ASTBoolLiteral.h
    AST/ASTBreakStatement.h
    AST/ASTBuilder.h
    AST/ASTBuiltinAttribute.h
    AST/ASTCallExpression.h
    AST/ASTCallStatement.h
    AST/ASTCompoundAssignmentStatement.h
    AST/ASTCompoundStatement.h
    AST/ASTConstAssert.h
    AST/ASTConstAssertStatement.h
    AST/ASTConstAttribute.h
    AST/ASTContinueStatement.h
    AST/ASTDeclaration.h
    AST/ASTDecrementIncrementStatement.h
    AST/ASTDiagnostic.h
    AST/ASTDiagnosticAttribute.h
    AST/ASTDiagnosticDirective.h
    AST/ASTDirective.h
    AST/ASTDiscardStatement.h
    AST/ASTElaboratedTypeExpression.h
    AST/ASTExpression.h
    AST/ASTFieldAccessExpression.h
    AST/ASTFloat16Literal.h
    AST/ASTFloat32Literal.h
    AST/ASTForStatement.h
    AST/ASTForward.h
    AST/ASTFunction.h
    AST/ASTGroupAttribute.h
    AST/ASTIdAttribute.h
    AST/ASTIdentifier.h
    AST/ASTIdentifierExpression.h
    AST/ASTIdentityExpression.h
    AST/ASTIfStatement.h
    AST/ASTIndexAccessExpression.h
    AST/ASTInterpolateAttribute.h
    AST/ASTInvariantAttribute.h
    AST/ASTLocationAttribute.h
    AST/ASTLoopStatement.h
    AST/ASTMustUseAttribute.h
    AST/ASTNode.h
    AST/ASTParameter.h
    AST/ASTPhonyStatement.h
    AST/ASTPointerDereference.h
    AST/ASTReferenceTypeExpression.h
    AST/ASTReturnStatement.h
    AST/ASTScopedVisitor.h
    AST/ASTScopedVisitorInlines.h
    AST/ASTSigned32Literal.h
    AST/ASTSizeAttribute.h
    AST/ASTStageAttribute.h
    AST/ASTStatement.h
    AST/ASTStringDumper.h
    AST/ASTStructure.h
    AST/ASTStructureMember.h
    AST/ASTSwitchStatement.h
    AST/ASTTypeAlias.h
    AST/ASTUnaryExpression.h
    AST/ASTUnsigned32Literal.h
    AST/ASTVariable.h
    AST/ASTVariableQualifier.h
    AST/ASTVariableStatement.h
    AST/ASTVisitor.h
    AST/ASTWhileStatement.h
    AST/ASTWorkgroupSizeAttribute.h

    Metal/MetalCodeGenerator.h
    Metal/MetalFunctionWriter.h
    )

if (APPLE AND SWIFT_REQUIRED AND ENABLE_WEBGPU_SWIFT)
    set(WGSLCore_SWIFT_INTEROP_SOURCES
        WGSLSwiftBridge.cpp
    )
    list(APPEND WGSLCore_UNIFIED_SOURCE_EXCLUDES "(^|/)WGSLSwiftBridge\\.cpp( |$)")
endif ()

# WGSLCore static library -- shared between wgslc and TestWGSL.
WEBKIT_COMPUTE_SOURCES(WGSLCore)
add_library(WGSLCore STATIC ${WGSLCore_SOURCES})
WEBKIT_ADD_TARGET_UNSAFE_BUFFER_WARNINGS(WGSLCore)
WEBKIT_ADD_PREFIX_HEADER(WGSLCore WGSLPrefix.h PREFIX_LANGUAGES CXX)
target_include_directories(WGSLCore PUBLIC
    ${CMAKE_CURRENT_BINARY_DIR}/../../..
    ${CMAKE_CURRENT_BINARY_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/AST
    ${CMAKE_CURRENT_SOURCE_DIR}/Metal)
target_link_libraries(WGSLCore PUBLIC WebKit::JavaScriptCore)
add_dependencies(WGSLCore wgsl-types)

if (APPLE AND SWIFT_REQUIRED AND ENABLE_WEBGPU_SWIFT)
    find_library(FOUNDATION_FRAMEWORK Foundation)
    set(WGSLCore_FRAMEWORKS
        JavaScriptCore
        WTF
        bmalloc
    )
    set(WGSLCore_DEPENDENCIES
        wgsl-types
    )
    target_sources(WGSLCore PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/AST.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/AliasAnalysis.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/AttributeValidator.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/BoundsCheck.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/CallGraph.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/ConstantFunctions.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/ConstantValue.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/Constraints.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/EntryPointRewriter.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/Evaluate.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/EvaluationOrderRewriter.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/GlobalSorting.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/GlobalVariableRewriter.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/IOValidator.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/Lexer.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/MangleNames.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/MetalCodeGenerator.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/Overload.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/Parser.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/PointerRewriter.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/Token.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/TypeCheck.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/TypeStore.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/Types.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/UniformityAnalysis.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/VisibilityValidator.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/WGSLEnums.swift
        ${CMAKE_CURRENT_SOURCE_DIR}/Swift/WGSLSwiftBridge.swift
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.swift
    )
    target_link_libraries(WGSLCore PUBLIC ${FOUNDATION_FRAMEWORK})
    webkit_target_add_swift_options(WGSLCore
        "-I${CMAKE_CURRENT_SOURCE_DIR}/Swift"
        "-I$<TARGET_PROPERTY:WTF,BINARY_DIR>"
        "-Xcc -I${WTF_FRAMEWORK_HEADERS_DIR}"
        "-Xcc -I${bmalloc_FRAMEWORK_HEADERS_DIR}"
        "-Xcc -I${CMAKE_BINARY_DIR}"
    )
    set(WGSLCore_SWIFT_EMIT_CLANG_HEADER_MIN_ACCESS internal)
    WEBKIT_SETUP_SWIFT_AND_GENERATE_SWIFT_CPP_INTEROP_HEADER(WGSLCore wgsl
        "${CMAKE_CURRENT_SOURCE_DIR}/Swift"
        "WGSLSwift-Generated.h")
    add_dependencies(WGSLCore_SwiftGeneratedDeps wgsl-types)
    if (WEBKIT_PLATFORM_MAC)
        WEBKIT_ORDER_SWIFT_COMPILE_AFTER(WGSLCore SwiftPrewarmMac)
    elseif (WEBKIT_SDK_IS_IOS_FAMILY AND NOT WEBKIT_SDK_IS_MACCATALYST)
        WEBKIT_ORDER_SWIFT_COMPILE_AFTER(WGSLCore SwiftPrewarmIOS)
    endif ()
    WEBKIT_DEFINE_SUBTARGET(WGSLCore_SwiftInterop WGSLCore ${WGSLCore_SWIFT_INTEROP_SOURCES})
    target_precompile_headers(WGSLCore_SwiftInterop REUSE_FROM WGSLCore)
    target_link_libraries(WGSLCore INTERFACE $<TARGET_OBJECTS:WGSLCore_SwiftInterop>)
endif ()

# wgslc executable
set(wgslc_SOURCES wgslc.cpp)
set(wgslc_LIBRARIES WGSLCore)
WEBKIT_EXECUTABLE_DECLARE(wgslc)
# Before WEBKIT_EXECUTABLE(), which reads the bundle properties.
if (WEBKIT_SDK_IS_IOS_FAMILY)
    set_target_properties(wgslc PROPERTIES MACOSX_BUNDLE FALSE)
endif ()
WEBKIT_EXECUTABLE(wgslc)
WEBKIT_REUSE_PREFIX_HEADER(wgslc WGSLCore WGSLPrefix.h PREFIX_LANGUAGES CXX)

install(TARGETS wgslc EXCLUDE_FROM_ALL
    RUNTIME DESTINATION "${LIBEXEC_INSTALL_DIR}"
    BUNDLE DESTINATION "${LIBEXEC_INSTALL_DIR}")
