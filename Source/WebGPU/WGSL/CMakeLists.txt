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

# Target 'wgsl-types' generates TypeDeclarations.h and TypeOverloads.h in the build tree.
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.h ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.h
    COMMAND ${Ruby_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/generator/main.rb
        ${CMAKE_CURRENT_SOURCE_DIR}/TypeDeclarations.rb
        ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.h
        ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.h
    DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/generator/main.rb
        ${CMAKE_CURRENT_SOURCE_DIR}/TypeDeclarations.rb
    )
add_custom_target(wgsl-types
    ALL
    DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.h ${CMAKE_CURRENT_BINARY_DIR}/TypeOverloads.h)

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

# The Swift WGSL compiler: the standard-library-only Swift module WGSL. WebGPU's WGSLModule.mm chooses between it
# and WGSLCore at run time, through WebGPU/WGSLBridge.swift.
if (SWIFT_REQUIRED AND ENABLE_WEBGPU_SWIFT)
# BEGIN WGSL_SOURCES
        set(WGSL_SOURCES
        AliasAnalysis.swift
        AttributeValidator.swift
        BoundsCheck.swift
        CallGraph.swift
        CompilationMessage.swift
        ConstantFunctions+Numeric.swift
        ConstantFunctions+Operators.swift
        ConstantFunctions+Packing.swift
        ConstantFunctions+Validation.swift
        ConstantFunctions.swift
        ConstantValue.swift
        Constraints.swift
        ContextProvider.swift
        EntryPointRewriter.swift
        Evaluate.swift
        EvaluationOrderRewriter.swift
        GlobalSorting.swift
        GlobalVariableRewriter+Callees.swift
        GlobalVariableRewriter+DefaultLayout.swift
        GlobalVariableRewriter+ExplicitLayout.swift
        GlobalVariableRewriter+Globals.swift
        GlobalVariableRewriter+Initialization.swift
        GlobalVariableRewriter+LayoutValidation.swift
        GlobalVariableRewriter+Packing.swift
        GlobalVariableRewriter+Reads.swift
        GlobalVariableRewriter.swift
        IOValidator.swift
        Lexer.swift
        MangleNames.swift
        MinBindingSizeWriteBack.swift
        ModuleState.swift
        Overload.swift
        Parser+Declarations.swift
        Parser+Expressions.swift
        Parser+Statements.swift
        Parser.swift
        PipelineConstants.swift
        PointerRewriter.swift
        Reflection.swift
        SourceSpan.swift
        Token.swift
        TypeCheck+Calls.swift
        TypeCheck+Declarations.swift
        TypeCheck+Expressions.swift
        TypeCheck+Statements.swift
        TypeCheck.swift
        TypeStore.swift
        Types.swift
        UniformityAnalysis+Expressions.swift
        UniformityAnalysis+Statements.swift
        UniformityAnalysis.swift
        VisibilityValidator.swift
        WGSL.swift
        WGSLEnums.swift
        WGSLFatal.swift
        WGSLShaderModule.swift

        AST/ASTAttributes.swift
        AST/ASTDeclarations.swift
        AST/ASTExpressions.swift
        AST/ASTIdentifier.swift
        AST/ASTNode.swift
        AST/ASTScopedVisitor.swift
        AST/ASTStatements.swift
        AST/ASTStringDumper.swift
        AST/ASTVisitor.swift
        AST/IRStorage.swift

        Metal/BinaryEmission.swift
        Metal/MSLWriter.swift
        Metal/MTLWorkarounds.swift
        Metal/MetalCodeGenerator.swift
        Metal/MetalFunctionWriter+Builtins.swift
        Metal/MetalFunctionWriter+Declarations.swift
        Metal/MetalFunctionWriter+Expressions.swift
        Metal/MetalFunctionWriter+Helpers.swift
        Metal/MetalFunctionWriter+Statements.swift
        Metal/MetalFunctionWriter+Types.swift
        Metal/MetalFunctionWriter.swift

        Support/ByteSink.swift
        Support/ByteSize.swift
        Support/CodeUnits.swift
        Support/ConstEvalArithmetic.swift
        Support/Containers.swift
        Support/Half.swift
        Support/LibM.swift
        Support/MessageText.swift
        Support/NumberParsing.swift
        Support/RecursionBudget.swift
        Support/WTFHashTable.swift
        Support/WTFNumberFormat.swift
    )
# END WGSL_SOURCES

    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.swift
        COMMAND ${Ruby_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/generator/swift.rb --swift
            ${CMAKE_CURRENT_SOURCE_DIR}/TypeDeclarations.rb
            ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.swift
        MAIN_DEPENDENCY ${CMAKE_CURRENT_SOURCE_DIR}/TypeDeclarations.rb
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/generator/swift.rb
        VERBATIM)
    list(APPEND WGSL_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/TypeDeclarations.swift)

    add_library(WGSL STATIC ${WGSL_SOURCES})
    set_target_properties(WGSL PROPERTIES Swift_MODULE_NAME WGSL)
    webkit_target_add_swift_options(WGSL
        "$<$<AND:$<COMPILE_LANGUAGE:Swift>,$<CONFIG:Debug>>:-DWGSL_UNOPTIMIZED>"
    )
endif ()
