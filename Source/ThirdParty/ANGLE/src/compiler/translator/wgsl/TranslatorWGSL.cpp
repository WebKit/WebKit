//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "compiler/translator/wgsl/TranslatorWGSL.h"
#include "common/unsafe_buffers.h"

#include <algorithm>
#include <functional>
#include <iostream>
#include <limits>
#include <string_view>
#include <variant>

#include "GLSLANG/ShaderLang.h"
#include "common/log_utils.h"
#include "common/span.h"
#include "compiler/translator/BaseTypes.h"
#include "compiler/translator/Common.h"
#include "compiler/translator/Diagnostics.h"
#include "compiler/translator/ImmutableString.h"
#include "compiler/translator/ImmutableStringBuilder.h"
#include "compiler/translator/InfoSink.h"
#include "compiler/translator/IntermNode.h"
#include "compiler/translator/Operator_autogen.h"
#include "compiler/translator/OutputTree.h"
#include "compiler/translator/StaticType.h"
#include "compiler/translator/SymbolUniqueId.h"
#include "compiler/translator/Types.h"
#include "compiler/translator/tree_ops/GatherDefaultUniforms.h"
#include "compiler/translator/tree_ops/MonomorphizeUnsupportedFunctions.h"
#include "compiler/translator/tree_ops/ReduceInterfaceBlocks.h"
#include "compiler/translator/tree_ops/RewriteArrayOfArrayOfOpaqueUniforms.h"
#include "compiler/translator/tree_ops/RewriteStructSamplers.h"
#include "compiler/translator/tree_ops/SeparateDeclarations.h"
#include "compiler/translator/tree_ops/glsl/apple/RewriteRowMajorMatrices.h"
#include "compiler/translator/tree_ops/wgsl/EmulateMutableFunctionParams.h"
#include "compiler/translator/tree_ops/wgsl/PullExpressionsIntoFunctions.h"
#include "compiler/translator/tree_ops/wgsl/RewriteMixedTypeMathExprs.h"
#include "compiler/translator/tree_ops/wgsl/RewriteMultielementSwizzleAssignment.h"
#include "compiler/translator/tree_util/BuiltIn_autogen.h"
#include "compiler/translator/tree_util/DriverUniform.h"
#include "compiler/translator/tree_util/FindMain.h"
#include "compiler/translator/tree_util/FindSymbolNode.h"
#include "compiler/translator/tree_util/IntermNode_util.h"
#include "compiler/translator/tree_util/IntermTraverse.h"
#include "compiler/translator/tree_util/ReplaceVariable.h"
#include "compiler/translator/tree_util/RewriteSampleMaskVariable.h"
#include "compiler/translator/tree_util/RunAtTheEndOfShader.h"
#include "compiler/translator/util.h"
#include "compiler/translator/wgsl/OutputUniformBlocks.h"
#include "compiler/translator/wgsl/RewritePipelineVariables.h"
#include "compiler/translator/wgsl/Utils.h"
#include "compiler/translator/wgsl/WGSLProgramPrelude.h"

namespace sh
{
namespace
{

constexpr bool kOutputTreeBeforeTranslation = false;
constexpr bool kOutputTranslatedShader      = false;

struct VarDecl
{
    const SymbolType symbolType = SymbolType::Empty;
    const ImmutableString &symbolName;
    const TType &type;
};

TUnorderedSet<TSymbolUniqueId> FindOverloadedFunctions(TIntermBlock *root)
{
    TSet<ImmutableString> funcNames;
    TUnorderedSet<TSymbolUniqueId> uniqueIds;
    for (TIntermNode *node : *root->getSequence())
    {
        if (TIntermFunctionDefinition *funcDef = node->getAsFunctionDefinition())
        {
            if (!funcNames.insert(funcDef->getFunction()->name()).second)
            {
                uniqueIds.insert(funcDef->getFunction()->uniqueId());
            }
        }
    }
    return uniqueIds;
}

struct OperatorInfo
{
    const char *opName;
    std::optional<WGSLWrapperFunction> wgslWrapperFn = std::nullopt;
    bool isPostfix                                   = false;

    bool IsSymbolicOperator() const { return opName && !std::isalnum(opName[0]); }
};

// Returns the address space of a pointer to the value modified by an assignment, increment or
// decrement node.
WgslPointerAddressSpace GetAddressSpaceOfModifiedValue(TIntermNode *assignmentOrIncrement)
{
    if (TIntermUnary *unary = assignmentOrIncrement->getAsUnaryNode())
    {
        return GetWgslAddressSpaceForPointer(unary->getOperand());
    }
    ASSERT(assignmentOrIncrement->getAsBinaryNode());
    return GetWgslAddressSpaceForPointer(assignmentOrIncrement->getAsBinaryNode()->getLeft());
}

// When emitting a list of statements, this determines whether a semicolon follows the statement.
bool RequiresSemicolonTerminator(TIntermNode &node)
{
    if (node.getAsBlock())
    {
        return false;
    }
    if (node.getAsLoopNode())
    {
        return false;
    }
    if (node.getAsSwitchNode())
    {
        return false;
    }
    if (node.getAsIfElseNode())
    {
        return false;
    }
    if (node.getAsFunctionDefinition())
    {
        return false;
    }
    if (node.getAsCaseNode())
    {
        return false;
    }

    return true;
}

// WGSL accepts only assignments, increments, decrements and function calls as expression
// statements, and rejects the calls of the built-in functions that return a value, which are
// @must_use. GLSL accepts any expression as a statement (GLSL ES 3.00 section 9), so the other
// expression statements are emitted as phony assignments, _ = expression;, which WGSL accepts for
// the values of constructible types.
bool NeedsPhonyAssignment(TIntermNode &node)
{
    TIntermTyped *expression = node.getAsTyped();
    if (!expression || expression->getType().getBasicType() == EbtVoid)
    {
        return false;
    }
    if (TIntermBinary *binary = expression->getAsBinaryNode())
    {
        return !IsAssignment(binary->getOp());
    }
    if (TIntermUnary *unary = expression->getAsUnaryNode())
    {
        return !IsAssignment(unary->getOp());
    }
    if (TIntermAggregate *aggregate = expression->getAsAggregate())
    {
        return aggregate->getOp() != EOpCallFunctionInAST &&
               aggregate->getOp() != EOpCallInternalRawFunction;
    }
    return true;
}

// For pretty formatting of the resulting WGSL text.
bool NewlinePad(TIntermNode &node)
{
    if (node.getAsFunctionDefinition())
    {
        return true;
    }
    if (TIntermDeclaration *declNode = node.getAsDeclarationNode())
    {
        ASSERT(declNode->getChildCount() == 1);
        TIntermNode &childNode = *declNode->getChildNode(0);
        if (TIntermSymbol *symbolNode = childNode.getAsSymbolNode())
        {
            const TVariable &var = symbolNode->variable();
            return var.getType().isStructSpecifier();
        }
        return false;
    }
    return false;
}

// A traverser that generates WGSL as it walks the AST.
class OutputWGSLTraverser : public TIntermTraverser
{
  public:
    OutputWGSLTraverser(TInfoSinkBase *sink,
                        RewritePipelineVarOutput *rewritePipelineVarOutput,
                        UniformBlockMetadata *uniformBlockMetadata,
                        WGSLGenerationMetadataForUniforms *arrayElementTypesInUniforms,
                        const TUnorderedSet<TSymbolUniqueId> *overloadedFunctions,
                        WGSLProgramPrelude *prelude,
                        GLenum shaderType);
    ~OutputWGSLTraverser() override;

    // Returns the description of the first construct of the shader that the translator doesn't
    // support, if any, in which case the output is incomplete.
    const TString &unhandledConstruct() const { return mUnhandledConstruct; }

    // The helper functions of the constructors that reference an argument more than once, which
    // are module-scope declarations.
    const TInfoSinkBase &constructorHelpers() const { return mConstructorHelpers; }

  protected:
    void visitSymbol(TIntermSymbol *node) override;
    void visitConstantUnion(TIntermConstantUnion *node) override;
    bool visitSwizzle(Visit visit, TIntermSwizzle *node) override;
    bool visitBinary(Visit visit, TIntermBinary *node) override;
    bool visitUnary(Visit visit, TIntermUnary *node) override;
    bool visitTernary(Visit visit, TIntermTernary *node) override;
    bool visitIfElse(Visit visit, TIntermIfElse *node) override;
    bool visitSwitch(Visit visit, TIntermSwitch *node) override;
    bool visitCase(Visit visit, TIntermCase *node) override;
    void visitFunctionPrototype(TIntermFunctionPrototype *node) override;
    bool visitFunctionDefinition(Visit visit, TIntermFunctionDefinition *node) override;
    bool visitAggregate(Visit visit, TIntermAggregate *node) override;
    bool visitBlock(Visit visit, TIntermBlock *node) override;
    bool visitGlobalQualifierDeclaration(Visit visit,
                                         TIntermGlobalQualifierDeclaration *node) override;
    bool visitDeclaration(Visit visit, TIntermDeclaration *node) override;
    bool visitLoop(Visit visit, TIntermLoop *node) override;
    bool visitBranch(Visit visit, TIntermBranch *node) override;
    void visitPreprocessorDirective(TIntermPreprocessorDirective *node) override;

  private:
    struct EmitVariableDeclarationConfig
    {
        EmitTypeConfig typeConfig;
        bool isParameter                                     = false;
        std::optional<WgslPointerAddressSpace> emitAsPointer = std::nullopt;
        bool isDeclaration                                   = false;
        bool isGlobalScope                                   = false;
    };

    // Records that the shader has a construct that the translator doesn't support, so that the
    // compilation fails instead of producing an invalid or incorrect shader.
    void markUnhandled(const char *construct);
    OperatorInfo unhandledOperator(TIntermNode *current, TOperator op);

    void groupedTraverse(TIntermNode &node);
    void emitNameOf(const VarDecl &decl);
    void emitBareTypeName(const TType &type);
    void emitType(const TType &type);
    void emitSingleConstant(const TConstantUnion *const constUnion);
    const TConstantUnion *emitConstantUnionArray(const TConstantUnion *const constUnion,
                                                 const size_t size);
    const TConstantUnion *emitConstantUnion(const TType &type,
                                            const TConstantUnion *constUnionBegin);
    bool isStatement(TIntermNode *current);
    OperatorInfo useOperatorAndGetInfo(TIntermNode *current,
                                       TOperator op,
                                       const TType &resultType,
                                       const TType *argType0,
                                       const TType *argType1,
                                       const TType *argType2);
    const TField &getDirectField(const TIntermTyped &fieldsNode, TIntermTyped &indexNode);
    void emitIndentation();
    void emitOpenBrace();
    void emitCloseBrace();
    bool emitBlock(angle::Span<TIntermNode *> nodes);
    void emitFunctionName(const TFunction &func);
    void emitFunctionSignature(const TFunction &func);
    void emitFunctionReturn(const TFunction &func);
    void emitFunctionParameter(const TFunction &func, const TVariable &param);
    void emitStructDeclaration(const TType &type);
    void emitVariableDeclaration(const VarDecl &decl,
                                 const EmitVariableDeclarationConfig &evdConfig);
    void emitArrayIndex(TIntermTyped &leftNode, TIntermTyped &rightNode);
    void emitStructIndex(TIntermBinary *binaryNode);
    void emitStructIndexNoUnwrapping(TIntermBinary *binaryNode);
    void emitTextureBuiltin(const TOperator op,
                            const TIntermSequence &args,
                            const TFunction &function);
    void emitIntegerTextureBuiltin(const TOperator op,
                                   const TIntermSequence &args,
                                   const ImmutableString &samplerName,
                                   TBasicType samplerType,
                                   const TFunction &function);
    void emitConstructor(const TType &type, const TIntermSequence &args);

    TInfoSinkBase mConstructorHelpers;
    int mConstructorHelperCount = 0;

    bool emitForLoop(TIntermLoop *);
    bool emitWhileLoop(TIntermLoop *);
    bool emulateDoWhileLoop(TIntermLoop *);

    TInfoSinkBase &mSink;
    const RewritePipelineVarOutput *mRewritePipelineVarOutput;
    const UniformBlockMetadata *mUniformBlockMetadata;
    WGSLGenerationMetadataForUniforms *mWGSLGenerationMetadataForUniforms;
    const TUnorderedSet<TSymbolUniqueId> *mOverloadedFunctions;
    WGSLProgramPrelude *mPrelude;
    const GLenum mShaderType;

    int mIndentLevel        = -1;
    int mLastIndentationPos = -1;

    TUnorderedSet<TSymbolUniqueId> mIsActuallyOfPointerType;

    TString mUnhandledConstruct;
};

OutputWGSLTraverser::OutputWGSLTraverser(
    TInfoSinkBase *sink,
    RewritePipelineVarOutput *rewritePipelineVarOutput,
    UniformBlockMetadata *uniformBlockMetadata,
    WGSLGenerationMetadataForUniforms *wgslGenerationMetadataForUniforms,
    const TUnorderedSet<TSymbolUniqueId> *overloadedFunctions,
    WGSLProgramPrelude *prelude,
    GLenum shaderType)
    : TIntermTraverser(true, false, false),
      mSink(*sink),
      mRewritePipelineVarOutput(rewritePipelineVarOutput),
      mUniformBlockMetadata(uniformBlockMetadata),
      mWGSLGenerationMetadataForUniforms(wgslGenerationMetadataForUniforms),
      mOverloadedFunctions(overloadedFunctions),
      mPrelude(prelude),
      mShaderType(shaderType)
{}

OutputWGSLTraverser::~OutputWGSLTraverser() = default;

void OutputWGSLTraverser::markUnhandled(const char *construct)
{
    if (mUnhandledConstruct.empty())
    {
        mUnhandledConstruct = construct;
    }
}

OperatorInfo OutputWGSLTraverser::unhandledOperator(TIntermNode *current, TOperator op)
{
    // The built-in functions are named by their function, and the operators by their symbol.
    const TFunction *function = nullptr;
    if (TIntermAggregate *aggregate = current->getAsAggregate())
    {
        function = aggregate->getFunction();
    }
    else if (TIntermUnary *unary = current->getAsUnaryNode())
    {
        function = unary->getFunction();
    }
    markUnhandled(function ? function->name().data() : GetOperatorString(op));
    return {"TODO_Operator"};
}

void OutputWGSLTraverser::groupedTraverse(TIntermNode &node)
{
    // TODO(anglebug.com/42267100): to make generated code more readable, do not always
    // emit parentheses like WGSL is some Lisp dialect.
    const bool emitParens = true;

    if (emitParens)
    {
        mSink << "(";
    }

    node.traverse(this);

    if (emitParens)
    {
        mSink << ")";
    }
}

void OutputWGSLTraverser::emitNameOf(const VarDecl &decl)
{
    WriteNameOf(mSink, decl.symbolType, decl.symbolName, kUserVariableNamePrefix);
}

void OutputWGSLTraverser::emitIndentation()
{
    ASSERT(mIndentLevel >= 0);

    if (mLastIndentationPos == mSink.size())
    {
        return;  // Line is already indented.
    }

    for (int i = 0; i < mIndentLevel; ++i)
    {
        mSink << "  ";
    }

    mLastIndentationPos = mSink.size();
}

void OutputWGSLTraverser::emitOpenBrace()
{
    ASSERT(mIndentLevel >= 0);

    emitIndentation();
    mSink << "{\n";
    ++mIndentLevel;
}

void OutputWGSLTraverser::emitCloseBrace()
{
    ASSERT(mIndentLevel >= 1);

    --mIndentLevel;
    emitIndentation();
    mSink << "}";
}

void OutputWGSLTraverser::visitSymbol(TIntermSymbol *symbolNode)
{
    const TVariable &var = symbolNode->variable();
    const TType &type    = var.getType();
    ASSERT(var.symbolType() != SymbolType::Empty);

    const bool isInputVar  = mRewritePipelineVarOutput->IsInputVar(var.uniqueId());
    const bool isOutputVar = mRewritePipelineVarOutput->IsOutputVar(var.uniqueId());

    // Default uniforms should no longer be referenced--they should all be in an interface block by
    // now. The built-in variables are the variables of the pipeline, or have been replaced, except
    // the ones that the translator doesn't support.
    // TODO(anglebug.com/376553328): gl_DepthRange should be handled by referencing driver
    // uniforms.
    if (type.getBasicType() == TBasicType::EbtVoid ||
        (IsDefaultUniform(type) && var.symbolType() != SymbolType::BuiltIn) ||
        (var.symbolType() == SymbolType::BuiltIn && !isInputVar && !isOutputVar))
    {
        markUnhandled(var.name().data());
        return;
    }

    // Accesses of pipeline variables should be rewritten as struct accesses.
    if (isInputVar)
    {
        mSink << kBuiltinInputStructName << ".";
        WriteNameOf(mSink, var, kUserVariableNamePrefix);
    }
    else if (isOutputVar)
    {
        mSink << kBuiltinOutputStructName << ".";
        WriteNameOf(mSink, var, kUserVariableNamePrefix);
    }
    else
    {
        // If this symbol refers to an outparam, that param was translated as a pointer and must
        // be dereferenced to be accessed.
        // Similarly, some symbol are actually pointers, even though in the GLSL AST they are
        // regular types (as GLSL does not have pointers, just out variables).
        const bool isOutParam = IsParamOut(var.getType().getQualifier());
        const bool isActuallyOfPointerType =
            mIsActuallyOfPointerType.contains(symbolNode->uniqueId());
        const bool needsDereference = isOutParam || isActuallyOfPointerType;
        if (needsDereference)
        {
            mSink << "(*";
        }
        WriteNameOf(mSink, var, kUserVariableNamePrefix);
        if (needsDereference)
        {
            mSink << ")";
        }
    }

    if (var.symbolType() == SymbolType::BuiltIn)
    {
        // Match the name of the struct field in `mRewritePipelineVarOutput`.
        mSink << "_";
    }
}

void OutputWGSLTraverser::emitSingleConstant(const TConstantUnion *const constUnion)
{
    switch (constUnion->getType())
    {
        case TBasicType::EbtBool:
        {
            mSink << (constUnion->getBConst() ? "true" : "false");
        }
        break;

        case TBasicType::EbtFloat:
        {
            float value = constUnion->getFConst();
            if (!std::isfinite(value))
            {
                // The declarations of constants that contain infinities and NaNs have been made
                // non-constant by RewriteNonFiniteConstantDeclarations(), as these are runtime
                // expressions.
                mSink << mPrelude->nonFiniteFloat(value);
            }
            else
            {
                mSink << value << "f";
            }
        }
        break;

        case TBasicType::EbtInt:
        {
            const int value = constUnion->getIConst();
            if (value == std::numeric_limits<int>::min())
            {
                // WGSL literals have no sign, and 2147483648i is out of the range of i32, so the
                // minimum is an AbstractInt converted into i32.
                mSink << "i32(" << value << ")";
            }
            else
            {
                mSink << value << "i";
            }
        }
        break;

        case TBasicType::EbtUInt:
        {
            mSink << constUnion->getUConst() << "u";
        }
        break;

        default:
        {
            markUnhandled("constant");
        }
    }
}

const TConstantUnion *OutputWGSLTraverser::emitConstantUnionArray(
    const TConstantUnion *const constUnion,
    const size_t size)
{
    const TConstantUnion *constUnionIterated = constUnion;
    for (size_t i = 0; i < size; i++, ANGLE_UNSAFE_TODO(constUnionIterated++))
    {
        emitSingleConstant(constUnionIterated);

        if (i != size - 1)
        {
            mSink << ", ";
        }
    }
    return constUnionIterated;
}

const TConstantUnion *OutputWGSLTraverser::emitConstantUnion(const TType &type,
                                                             const TConstantUnion *constUnionBegin)
{
    const TConstantUnion *constUnionCurr = constUnionBegin;
    const TStructure *structure          = type.getStruct();
    if (structure)
    {
        emitType(type);
        // Structs are constructed with parentheses in WGSL.
        mSink << "(";
        // Emit the constructor parameters. Both GLSL and WGSL require there to be the same number
        // of parameters as struct fields.
        const TFieldList &fields = structure->fields();
        for (size_t i = 0; i < fields.size(); ++i)
        {
            const TType *fieldType = fields[i]->type();
            constUnionCurr         = emitConstantUnion(*fieldType, constUnionCurr);
            if (i != fields.size() - 1)
            {
                mSink << ", ";
            }
        }
        mSink << ")";
    }
    else
    {
        size_t size = type.getObjectSize();
        // If the type's size is more than 1, the type needs to be written with parentheses. This
        // applies for vectors, matrices, and arrays.
        bool writeType = size > 1;
        if (writeType)
        {
            emitType(type);
            mSink << "(";
        }
        constUnionCurr = emitConstantUnionArray(constUnionCurr, size);
        if (writeType)
        {
            mSink << ")";
        }
    }
    return constUnionCurr;
}

void OutputWGSLTraverser::visitConstantUnion(TIntermConstantUnion *constValueNode)
{
    emitConstantUnion(constValueNode->getType(), constValueNode->getConstantValue());
}

bool OutputWGSLTraverser::visitSwizzle(Visit, TIntermSwizzle *swizzleNode)
{
    groupedTraverse(*swizzleNode->getOperand());
    mSink << "." << swizzleNode->getOffsetsAsXYZW();

    return false;
}

bool OutputWGSLTraverser::isStatement(TIntermNode *current)
{
    if (getParentNode()->getAsLoopNode() != nullptr || getParentNode()->getAsBlock() != nullptr)
    {
        return current->getAsBlock() == nullptr;
    }
    return false;
}

OperatorInfo OutputWGSLTraverser::useOperatorAndGetInfo(TIntermNode *current,
                                                        TOperator op,
                                                        const TType &resultType,
                                                        const TType *argType0,
                                                        const TType *argType1,
                                                        const TType *argType2)
{
    switch (op)
    {
        case TOperator::EOpComma:
            // WGSL does not have a comma operator or any other way to implement "statement list as
            // an expression", so nested expressions will have to be pulled out into statements.
            // This should have been done by a preprocessing.
            UNREACHABLE();
            return unhandledOperator(current, op);
        case TOperator::EOpInitialize:
            return {"="};
        // Assignments are always statements in WGSL and do not yield a value, so they are
        // implemented as functions, unless the current expression is a statement and is a scalar
        // integer, in which case the normal postfix operator will do.
        case TOperator::EOpAssign:
        // Compound assignments now exist: https://www.w3.org/TR/WGSL/#compound-assignment-sec
        case TOperator::EOpAddAssign:
        case TOperator::EOpSubAssign:
        case TOperator::EOpMulAssign:
        case TOperator::EOpDivAssign:
        case TOperator::EOpIModAssign:
        case TOperator::EOpBitShiftLeftAssign:
        case TOperator::EOpBitShiftRightAssign:
        case TOperator::EOpBitwiseAndAssign:
        case TOperator::EOpBitwiseXorAssign:
        case TOperator::EOpBitwiseOrAssign:
        case TOperator::EOpVectorTimesScalarAssign:
        case TOperator::EOpVectorTimesMatrixAssign:
        case TOperator::EOpMatrixTimesScalarAssign:
        case TOperator::EOpMatrixTimesMatrixAssign:
            // WGSL defines / and /= for scalars and vectors only, so a matrix /= is a function.
            if (isStatement(current) && !(op == TOperator::EOpDivAssign && argType0->isMatrix()))
            {
                return {GetOperatorString(op)};
            }
            else
            {
                return OperatorInfo{nullptr,
                                    mPrelude->assign(*argType0, *argType1, op,
                                                     GetAddressSpaceOfModifiedValue(current))};
            }

        case TOperator::EOpAdd:
            return {"+"};
        case TOperator::EOpSub:
            return {"-"};
        case TOperator::EOpMul:
            return {"*"};
        case TOperator::EOpDiv:
            ASSERT(argType0->isMatrix() == argType1->isMatrix());
            if (argType0->isMatrix() && argType1->isMatrix())
            {
                return OperatorInfo{nullptr, mPrelude->matrixDivide(*argType0)};
            }
            return {"/"};
        // GLSL ES 3.00 section 5.9 leaves the integer % undefined when an operand is negative.
        case TOperator::EOpIMod:
            return {"%"};
        // GLSL ES 3.00 section 8.3 defines mod(x, y) as x - y * floor(x / y), but the % of WGSL
        // computes x - y * trunc(x / y) for floats, so mod() is a function of the prelude.
        case TOperator::EOpMod:
            return {mPrelude->builtInFunction(op, resultType, {argType0, argType1}).data()};
        // TODO(anglebug.com/42267100): bitwise operations can be between scalars and vectors, but
        // not in WGSL.
        case TOperator::EOpBitShiftLeft:
            return {"<<"};
        case TOperator::EOpBitShiftRight:
            return {">>"};
        case TOperator::EOpBitwiseAnd:
            return {"&"};
        case TOperator::EOpBitwiseXor:
            return {"^"};
        case TOperator::EOpBitwiseOr:
            return {"|"};
        case TOperator::EOpLessThan:
            return {"<"};
        case TOperator::EOpGreaterThan:
            return {">"};
        case TOperator::EOpLessThanEqual:
            return {"<="};
        case TOperator::EOpGreaterThanEqual:
            return {">="};
        // Component-wise comparisons are done with regular infix operators in WGSL:
        // https://www.w3.org/TR/WGSL/#comparison-expr
        case TOperator::EOpLessThanComponentWise:
            return {"<"};
        case TOperator::EOpLessThanEqualComponentWise:
            return {"<="};
        case TOperator::EOpGreaterThanEqualComponentWise:
            return {">="};
        case TOperator::EOpGreaterThanComponentWise:
            return {">"};
        case TOperator::EOpLogicalOr:
            return {"||"};
        // Logical XOR is only applied to boolean expressions so it's the same as "not equals".
        // Neither short-circuits.
        case TOperator::EOpLogicalXor:
            return {"!="};
        case TOperator::EOpLogicalAnd:
            return {"&&"};
        case TOperator::EOpNegative:
            if (argType0->isMatrix())
            {
                // WGSL defines unary - for scalars and vectors only, so scale by -1.
                return OperatorInfo{
                    "", WGSLWrapperFunction{ImmutableString("(-1.0f * "), ImmutableString(")")}};
            }
            return {"-"};
        case TOperator::EOpPositive:
            return {""};
        case TOperator::EOpLogicalNot:
            return {"!"};
        // Component-wise not done with normal prefix unary operator in WGSL:
        // https://www.w3.org/TR/WGSL/#logical-expr
        case TOperator::EOpNotComponentWise:
            return {"!"};
        case TOperator::EOpBitwiseNot:
            return {"~"};
        // ++ and -- are always statements in WGSL and do not yield a value, so they are
        // implemented as functions, unless the current expression is a statement and is a scalar
        // integer, in which case the normal postfix operator will do.
        // Note that WGSL only allows increments of scalar integers, so this also uses a function to
        // increment floats.
        case TOperator::EOpPostIncrement:
            if (isStatement(current) && argType0->isScalarInt())
            {
                return OperatorInfo{"++", std::nullopt, /*isPostfix=*/true};
            }
            else
            {
                return OperatorInfo{
                    "", mPrelude->postIncrement(*argType0, GetAddressSpaceOfModifiedValue(current))};
            }
        case TOperator::EOpPostDecrement:
            if (isStatement(current) && argType0->isScalarInt())
            {
                return OperatorInfo{"--", std::nullopt, /*isPostfix=*/true};
            }
            else
            {
                return OperatorInfo{
                    "", mPrelude->postDecrement(*argType0, GetAddressSpaceOfModifiedValue(current))};
            }
        // NOTE: ++ and -- can only be postfix unary operators in WGSL. If the current expression is
        // a statement and is a scalar integer, just use the postfix operator, otherwise use a
        // function call as above.
        case TOperator::EOpPreIncrement:
            if (isStatement(current) && argType0->isScalarInt())
            {
                return OperatorInfo{"++", std::nullopt, /*isPostfix=*/true};
            }
            else
            {
                return OperatorInfo{
                    "", mPrelude->preIncrement(*argType0, GetAddressSpaceOfModifiedValue(current))};
            }
        case TOperator::EOpPreDecrement:
            if (isStatement(current) && argType0->isScalarInt())
            {
                return OperatorInfo{"--", std::nullopt, /*isPostfix=*/true};
            }
            else
            {
                return OperatorInfo{
                    "", mPrelude->preDecrement(*argType0, GetAddressSpaceOfModifiedValue(current))};
            }
        case TOperator::EOpVectorTimesScalar:
            return {"*"};
        case TOperator::EOpVectorTimesMatrix:
            return {"*"};
        case TOperator::EOpMatrixTimesVector:
            return {"*"};
        case TOperator::EOpMatrixTimesScalar:
            return {"*"};
        case TOperator::EOpMatrixTimesMatrix:
            return {"*"};
        case TOperator::EOpEqualComponentWise:
            return {"=="};
        case TOperator::EOpNotEqualComponentWise:
            return {"!="};

        // GLSL == and != compare whole values (GLSL ES 3.00 section 5.7), but the == and != of WGSL
        // compare vectors component-wise, returning a boolean vector, and WGSL has no == and != for
        // structs, arrays and matrices, which are compared with functions of the prelude.
        case TOperator::EOpEqual:
            if (NeedsEqualFunction(*argType0))
            {
                return OperatorInfo{nullptr, mPrelude->equal(*argType0)};
            }
            if (argType0->isVector())
            {
                return {"==", WGSLWrapperFunction{ImmutableString("all("), ImmutableString(")")}};
            }
            return {"=="};

        case TOperator::EOpNotEqual:
            if (NeedsEqualFunction(*argType0))
            {
                return OperatorInfo{nullptr, mPrelude->notEqual(*argType0)};
            }
            // Vectors differ if any of their components do.
            if (argType0->isVector())
            {
                return {"!=", WGSLWrapperFunction{ImmutableString("any("), ImmutableString(")")}};
            }
            return {"!="};

        case TOperator::EOpKill:
        case TOperator::EOpReturn:
        case TOperator::EOpBreak:
        case TOperator::EOpContinue:
            // These should all be emitted in visitBranch().
            UNREACHABLE();
            return unhandledOperator(current, op);
        case TOperator::EOpRadians:
            return {"radians"};
        case TOperator::EOpDegrees:
            return {"degrees"};
        case TOperator::EOpAtan:
            return argType1 == nullptr ? OperatorInfo{"atan"} : OperatorInfo{"atan2"};
        // The geometric functions of WGSL take vectors only, but GLSL defines faceforward(),
        // reflect() and refract() for floats too (GLSL ES 3.00 section 8.5), which are functions of
        // the prelude.
        case TOperator::EOpRefract:
            return argType0->isVector()
                       ? OperatorInfo{"refract"}
                       : OperatorInfo{
                             mPrelude
                                 ->builtInFunction(op, resultType, {argType0, argType1, argType2})
                                 .data()};
        case TOperator::EOpDistance:
            return {"distance"};
        case TOperator::EOpLength:
            return {"length"};
        case TOperator::EOpDot:
            return argType0->isVector() ? OperatorInfo{"dot"} : OperatorInfo{"*"};
        case TOperator::EOpNormalize:
            return argType0->isVector() ? OperatorInfo{"normalize"} : OperatorInfo{"sign"};
        case TOperator::EOpFaceforward:
            return argType0->isVector()
                       ? OperatorInfo{"faceForward"}
                       : OperatorInfo{
                             mPrelude
                                 ->builtInFunction(op, resultType, {argType0, argType1, argType2})
                                 .data()};
        case TOperator::EOpReflect:
            return argType0->isVector()
                       ? OperatorInfo{"reflect"}
                       : OperatorInfo{
                             mPrelude->builtInFunction(op, resultType, {argType0, argType1})
                                 .data()};
        // WGSL has no component-wise product of matrices (GLSL ES 3.00 section 8.6).
        case TOperator::EOpMatrixCompMult:
            return {mPrelude->builtInFunction(op, resultType, {argType0, argType1}).data()};
        // WGSL has no outer product of vectors (GLSL ES 3.00 section 8.6).
        case TOperator::EOpOuterProduct:
            return {mPrelude->builtInFunction(op, resultType, {argType0, argType1}).data()};
        case TOperator::EOpSign:
            return {"sign"};

        case TOperator::EOpAbs:
            return {"abs"};
        case TOperator::EOpAll:
            return {"all"};
        case TOperator::EOpAny:
            return {"any"};
        case TOperator::EOpSin:
            return {"sin"};
        case TOperator::EOpCos:
            return {"cos"};
        case TOperator::EOpTan:
            return {"tan"};
        case TOperator::EOpAsin:
            return {"asin"};
        case TOperator::EOpAcos:
            return {"acos"};
        case TOperator::EOpSinh:
            return {"sinh"};
        case TOperator::EOpCosh:
            return {"cosh"};
        case TOperator::EOpTanh:
            return {"tanh"};
        case TOperator::EOpAsinh:
            return {"asinh"};
        case TOperator::EOpAcosh:
            return {"acosh"};
        case TOperator::EOpAtanh:
            return {"atanh"};
        case TOperator::EOpFma:
            return {"fma"};
        // TODO(anglebug.com/42267100): Won't accept pow(vec<f32>, f32).
        // https://github.com/gpuweb/gpuweb/discussions/2204#:~:text=Similarly%20pow(vec3%3Cf32%3E%2C%20f32)%20works%20in%20GLSL%20but%20not%20WGSL
        case TOperator::EOpPow:
            return {"pow"};  // GLSL's pow excludes negative x
        case TOperator::EOpExp:
            return {"exp"};
        case TOperator::EOpExp2:
            return {"exp2"};
        case TOperator::EOpLog:
            return {"log"};
        case TOperator::EOpLog2:
            return {"log2"};
        case TOperator::EOpSqrt:
            return {"sqrt"};
        case TOperator::EOpFloor:
            return {"floor"};
        case TOperator::EOpTrunc:
            return {"trunc"};
        case TOperator::EOpCeil:
            return {"ceil"};
        case TOperator::EOpFract:
            return {"fract"};
        case TOperator::EOpMin:
            return {"min"};
        case TOperator::EOpMax:
            return {"max"};
        case TOperator::EOpRound:
            return {
                "round"};  // TODO(anglebug.com/42267100): this is wrong and must round away from
                           // zero if there is a tie. This always rounds to the even number.
        case TOperator::EOpRoundEven:
            return {"round"};
        // TODO(anglebug.com/42267100):
        // https://github.com/gpuweb/gpuweb/discussions/2204#:~:text=clamp(vec2%3Cf32%3E%2C%20f32%2C%20f32)%20works%20in%20GLSL%20but%20not%20WGSL%3B%20etc.
        // Need to expand clamp(vec<f32>, low : f32, high : f32) ->
        // clamp(vec<f32>, vec<f32>(low), vec<f32>(high))
        case TOperator::EOpClamp:
            return {"clamp"};
        case TOperator::EOpSaturate:
            return {"saturate"};
        case TOperator::EOpMix:
            // mix(x, y, a) with a bool or a bvec a selects the components of y where a is true and
            // those of x where it is false (GLSL ES 3.00 section 8.3), as select(x, y, a) does.
            if (argType2->getBasicType() == EbtBool)
            {
                return {"select"};
            }
            return {"mix"};
        case TOperator::EOpStep:
            return {"step"};
        case TOperator::EOpSmoothstep:
            return {"smoothstep"};
        case TOperator::EOpModf:
            // RewriteModf() replaces the calls of modf().
            UNREACHABLE();
            return unhandledOperator(current, op);
        case TOperator::EOpIsnan:
        case TOperator::EOpIsinf:
            // TODO(anglebug.com/42267100): WGSL does not allow NaNs or infinity.
            // What to do about shaders that require this?
            // Implementations are allowed to assume overflow, infinities, and NaNs are not present
            // at runtime, however. https://www.w3.org/TR/WGSL/#floating-point-evaluation
            return unhandledOperator(current, op);
        case TOperator::EOpLdexp:
            // TODO(anglebug.com/42267100): won't accept first arg vector, second arg scalar
            return {"ldexp"};
        case TOperator::EOpFrexp:
            return {"frexp"};  // TODO(anglebug.com/42267100): returns a struct
        case TOperator::EOpInversesqrt:
            return {"inverseSqrt"};
        case TOperator::EOpCross:
            return {"cross"};
            // TODO(anglebug.com/42267100): are these the same? dpdxCoarse() vs dpdxFine()?
        case TOperator::EOpDFdx:
            return {"dpdx"};
        case TOperator::EOpDFdy:
            return {"dpdy"};
        case TOperator::EOpFwidth:
            return {"fwidth"};
        case TOperator::EOpTranspose:
            return {"transpose"};
        case TOperator::EOpDeterminant:
            return {"determinant"};

        // WGSL has no inverse of matrices (GLSL ES 3.00 section 8.6).
        // https://github.com/gpuweb/gpuweb/issues/4115
        case TOperator::EOpInverse:
            return {mPrelude->builtInFunction(op, resultType, {argType0}).data()};

        // TODO(anglebug.com/42267100): these interpolateAt*() are not builtin
        case TOperator::EOpInterpolateAtCentroid:
            return unhandledOperator(current, op);
        case TOperator::EOpInterpolateAtSample:
            return unhandledOperator(current, op);
        case TOperator::EOpInterpolateAtOffset:
            return unhandledOperator(current, op);
        case TOperator::EOpInterpolateAtCenter:
            return unhandledOperator(current, op);

        case TOperator::EOpFloatBitsToInt:
        case TOperator::EOpFloatBitsToUint:
        case TOperator::EOpIntBitsToFloat:
        case TOperator::EOpUintBitsToFloat:
        {
#define BITCAST_SCALAR()                               \
    do                                                 \
        switch (resultType.getBasicType())             \
        {                                              \
            case TBasicType::EbtInt:                   \
                return {"bitcast<i32>"};               \
            case TBasicType::EbtUInt:                  \
                return {"bitcast<u32>"};               \
            case TBasicType::EbtFloat:                 \
                return {"bitcast<f32>"};               \
            default:                                   \
                return unhandledOperator(current, op); \
        }                                              \
    while (false)

#define BITCAST_VECTOR(vecSize)                          \
    do                                                   \
        switch (resultType.getBasicType())               \
        {                                                \
            case TBasicType::EbtInt:                     \
                return {"bitcast<vec" vecSize "<i32>>"}; \
            case TBasicType::EbtUInt:                    \
                return {"bitcast<vec" vecSize "<u32>>"}; \
            case TBasicType::EbtFloat:                   \
                return {"bitcast<vec" vecSize "<f32>>"}; \
            default:                                     \
                return unhandledOperator(current, op);   \
        }                                                \
    while (false)

            if (resultType.isScalar())
            {
                BITCAST_SCALAR();
            }
            else if (resultType.isVector())
            {
                switch (resultType.getNominalSize())
                {
                    case 2:
                        BITCAST_VECTOR("2");
                    case 3:
                        BITCAST_VECTOR("3");
                    case 4:
                        BITCAST_VECTOR("4");
                    default:
                        UNREACHABLE();
                        return {nullptr};
                }
            }
            else
            {
                return unhandledOperator(current, op);
            }

#undef BITCAST_SCALAR
#undef BITCAST_VECTOR
        }

        case TOperator::EOpPackUnorm2x16:
            return {"pack2x16unorm"};
        case TOperator::EOpPackSnorm2x16:
            return {"pack2x16snorm"};

        case TOperator::EOpPackUnorm4x8:
            return {"pack4x8unorm"};
        case TOperator::EOpPackSnorm4x8:
            return {"pack4x8snorm"};

        case TOperator::EOpUnpackUnorm2x16:
            return {"unpack2x16unorm"};
        case TOperator::EOpUnpackSnorm2x16:
            return {"unpack2x16snorm"};

        case TOperator::EOpUnpackUnorm4x8:
            return {"unpack4x8unorm"};
        case TOperator::EOpUnpackSnorm4x8:
            return {"unpack4x8snorm"};

        case TOperator::EOpPackHalf2x16:
            return {"pack2x16float"};
        case TOperator::EOpUnpackHalf2x16:
            return {"unpack2x16float"};

        case TOperator::EOpBarrier:
            UNREACHABLE();
            return unhandledOperator(current, op);
        case TOperator::EOpMemoryBarrier:
            // TODO(anglebug.com/42267100): does this exist in WGPU? Device-scoped memory barrier?
            // Maybe storageBarrier()?
            UNREACHABLE();
            return unhandledOperator(current, op);
        case TOperator::EOpGroupMemoryBarrier:
            return {"workgroupBarrier"};
        case TOperator::EOpMemoryBarrierAtomicCounter:
        case TOperator::EOpMemoryBarrierBuffer:
        case TOperator::EOpMemoryBarrierShared:
            UNREACHABLE();
            return unhandledOperator(current, op);
        case TOperator::EOpAtomicAdd:
            return {"atomicAdd"};
        case TOperator::EOpAtomicMin:
            return {"atomicMin"};
        case TOperator::EOpAtomicMax:
            return {"atomicMax"};
        case TOperator::EOpAtomicAnd:
            return {"atomicAnd"};
        case TOperator::EOpAtomicOr:
            return {"atomicOr"};
        case TOperator::EOpAtomicXor:
            return {"atomicXor"};
        case TOperator::EOpAtomicExchange:
            return {"atomicExchange"};
        case TOperator::EOpAtomicCompSwap:
            return {"atomicCompareExchangeWeak"};  // TODO(anglebug.com/42267100): returns a struct.
        // The integer functions of GLSL ES 3.10 section 8.8. The WGSL built-ins have the same
        // results for the arguments for which GLSL defines them.
        case TOperator::EOpBitfieldExtract:
            // The offset and bits arguments are ints, and u32 in WGSL.
            return {
                mPrelude->builtInFunction(op, resultType, {argType0, argType1, argType2}).data()};
        case TOperator::EOpBitfieldInsert:
            // The offset and bits arguments are both ints, and u32 in WGSL.
            return {
                mPrelude->builtInFunction(op, resultType, {argType0, argType1, argType2, argType2})
                    .data()};
        case TOperator::EOpBitfieldReverse:
            return {"reverseBits"};
        // bitCount(), findLSB() and findMSB() return ints for uints too, but the WGSL built-ins
        // return values of the type of their argument, which i32() reinterprets as GLSL requires:
        // the -1 of findLSB() and findMSB() for zero is 0xffffffff for u32.
        case TOperator::EOpBitCount:
        case TOperator::EOpFindLSB:
        case TOperator::EOpFindMSB:
        {
            const char *name = op == TOperator::EOpBitCount  ? "countOneBits"
                               : op == TOperator::EOpFindLSB ? "firstTrailingBit"
                                                             : "firstLeadingBit";
            if (argType0->getBasicType() != EbtUInt)
            {
                return {name};
            }
            ASSERT(resultType.getBasicType() == EbtInt);
            const ImmutableString conversion =
                resultType.isVector()
                    ? BuildConcatenatedImmutableString(
                          "vec", static_cast<int>(resultType.getNominalSize()), "<i32>(")
                    : ImmutableString("i32(");
            return {name, WGSLWrapperFunction{conversion, ImmutableString(")")}};
        }
        case TOperator::EOpUaddCarry:
        case TOperator::EOpUsubBorrow:
        case TOperator::EOpUmulExtended:
        case TOperator::EOpImulExtended:
        case TOperator::EOpEmitVertex:
        case TOperator::EOpEndPrimitive:
        case TOperator::EOpArrayLength:
            return unhandledOperator(current, op);

        case TOperator::EOpNull:
        case TOperator::EOpConstruct:
        case TOperator::EOpCallFunctionInAST:
        case TOperator::EOpCallInternalRawFunction:
        case TOperator::EOpIndexDirect:
        case TOperator::EOpIndexIndirect:
        case TOperator::EOpIndexDirectStruct:
        case TOperator::EOpIndexDirectInterfaceBlock:
            UNREACHABLE();
            return {nullptr};
        default:
            // Any other built-in function.
            return {nullptr};
    }
}

const TField &OutputWGSLTraverser::getDirectField(const TIntermTyped &fieldsNode,
                                                  TIntermTyped &indexNode)
{
    const TType &fieldsType = fieldsNode.getType();

    const TFieldListCollection *fieldListCollection = fieldsType.getStruct();
    if (fieldListCollection == nullptr)
    {
        fieldListCollection = fieldsType.getInterfaceBlock();
    }
    ASSERT(fieldListCollection);

    const TIntermConstantUnion *indexNodeAsConstantUnion = indexNode.getAsConstantUnion();
    ASSERT(indexNodeAsConstantUnion);
    const TConstantUnion &index = *indexNodeAsConstantUnion->getConstantValue();

    ASSERT(index.getType() == TBasicType::EbtInt);

    const TFieldList &fieldList = fieldListCollection->fields();
    const int indexVal          = index.getIConst();
    const TField &field         = *fieldList[indexVal];

    return field;
}

// Indexes arrays but also matrices.
void OutputWGSLTraverser::emitArrayIndex(TIntermTyped &leftNode, TIntermTyped &rightNode)
{
    TType leftType = leftNode.getType();

    // Each element of an array of uniform blocks is a WGSL variable of its own, named
    // <name>__<index> (see OutputUniformBlocksAndSamplers()). ESSL 3.00 section 4.3.7 allows only
    // constant integral expressions as their indices.
    if (TIntermSymbol *blockArray = leftNode.getAsSymbolNode())
    {
        const TStructure *structure = leftType.getStruct();
        if (leftType.getQualifier() == EvqBuffer && leftType.isArray() && structure &&
            structure->isImplementingInterfaceBlock())
        {
            const TIntermConstantUnion *indexNode = rightNode.getAsConstantUnion();
            if (!indexNode)
            {
                markUnhandled("dynamically indexed array of uniform blocks");
                return;
            }
            const TConstantUnion &index = *indexNode->getConstantValue();
            WriteNameOf(mSink, blockArray->variable(), kUserVariableNamePrefix);
            mSink << kSamplerArrayElementSeparator
                  << (index.getType() == EbtUInt ? index.getUConst()
                                                 : static_cast<unsigned int>(index.getIConst()));
            return;
        }
    }

    // Some arrays within the uniform address space have their element types wrapped in a struct
    // when generating WGSL, so this unwraps the element (as an optimization of converting the
    // entire array back to the unwrapped type).
    bool needsUnwrapping                  = false;
    bool isUniformMatrixNeedingConversion = false;
    bool isUniformBoolNeedingConversion   = false;
    TIntermBinary *leftNodeBinary         = leftNode.getAsBinaryNode();
    if (leftNodeBinary && leftNodeBinary->getOp() == TOperator::EOpIndexDirectStruct)
    {
        const TStructure *structure = leftNodeBinary->getLeft()->getType().getStruct();

        bool isInUniformAddressSpace =
            mUniformBlockMetadata->structsInUniformAddressSpace.count(structure->uniqueId().get());

        needsUnwrapping =
            structure && ElementTypeNeedsUniformWrapperStruct(isInUniformAddressSpace, &leftType);

        isUniformMatrixNeedingConversion = isInUniformAddressSpace && IsMatCx2(&leftType);

        isUniformBoolNeedingConversion =
            isInUniformAddressSpace && leftType.getBasicType() == EbtBool;

        ASSERT(!needsUnwrapping || !isUniformMatrixNeedingConversion);
    }

    enum class ConversionScope
    {
        kNoConversionFunction,
        kConvertTheIndexedMatrix,
        kConvertTheWholeArrayIndexExpression,
    };

    ConversionScope conversionFunctionScope = ConversionScope::kNoConversionFunction;

    // Emit the left side, which should be of type matrix or array (including array of matrices).
    if (needsUnwrapping || isUniformMatrixNeedingConversion || isUniformBoolNeedingConversion)
    {
        if (isUniformMatrixNeedingConversion)
        {
            // If this array index expression is yielding an std140 matCx2 (i.e.
            // array<ANGLE_wrapped_vec2, C>), just convert the entire expression to a WGSL matCx2,
            // instead of converting the entire array of std140 matCx2s into an array of WGSL
            // matCx2s and then indexing into it.
            //
            // NOTE: this could also be indexing a column vector of a matrix.
            TType baseType = leftType;
            baseType.toArrayBaseType();
            mSink << MakeMatCx2ConversionFunctionName(&baseType) << "(";
            // Make sure the conversion function referenced here is actually generated in the
            // resulting WGSL.
            mWGSLGenerationMetadataForUniforms->outputMatCx2Conversion.insert(baseType);

            // If this an index of a single matrix, it needs conversion *before* indexing.
            // Otherwise, if this is a index of an array of matrices, it needs conversion *after*
            // indexing.
            if (leftType.isArray())
            {
                conversionFunctionScope = ConversionScope::kConvertTheWholeArrayIndexExpression;
            }
            else
            {
                conversionFunctionScope = ConversionScope::kConvertTheIndexedMatrix;
            }
        }
        else if (isUniformBoolNeedingConversion)
        {
            // Convert just this one array element into a bool instead of converting the entire
            // array into an array of booleans and indexing into that.
            OutputUniformBoolOrBvecConversion(mSink, leftType);
            conversionFunctionScope = ConversionScope::kConvertTheWholeArrayIndexExpression;
        }
        emitStructIndexNoUnwrapping(leftNodeBinary);

        if (conversionFunctionScope == ConversionScope::kConvertTheIndexedMatrix)
        {
            mSink << ")";
        }
    }
    else
    {
        groupedTraverse(leftNode);
    }

    mSink << "[";
    const TConstantUnion *constIndex = rightNode.getConstantValue();
    // If the array index is a constant that we can statically verify is within array
    // bounds, just emit that constant.
    if (!leftType.isUnsizedArray() && constIndex != nullptr && constIndex->getType() == EbtInt &&
        constIndex->getIConst() >= 0 &&
        constIndex->getIConst() < static_cast<int>(leftType.isArray()
                                                       ? leftType.getOutermostArraySize()
                                                       : leftType.getNominalSize()))
    {
        emitSingleConstant(constIndex);
    }
    else
    {
        // If the array index is not a constant within the bounds of the array, clamp the
        // index.
        mSink << "clamp(";
        groupedTraverse(rightNode);
        mSink << ", 0, ";
        // Now find the array size and clamp it.
        if (leftType.isUnsizedArray())
        {
            // TODO(anglebug.com/42267100): This is a bug to traverse the `leftNode` a
            // second time if `leftNode` has side effects (and could also have performance
            // implications). This should be stored in a temporary variable. This might also
            // be a bug in the MSL shader compiler.
            mSink << "arrayLength(&";
            groupedTraverse(leftNode);
            mSink << ")";
        }
        else
        {
            uint32_t maxSize;
            if (leftType.isArray())
            {
                maxSize = leftType.getOutermostArraySize() - 1;
            }
            else
            {
                maxSize = leftType.getNominalSize() - 1;
            }
            mSink << maxSize;
        }
        // End the clamp() function.
        mSink << ")";
    }
    // End the array index operation.
    mSink << "]";

    if (needsUnwrapping)
    {
        mSink << "." << kWrappedStructFieldName;
    }

    if (conversionFunctionScope == ConversionScope::kConvertTheWholeArrayIndexExpression)
    {
        // Close conversion function call
        mSink << ")";
    }
}

void OutputWGSLTraverser::emitStructIndex(TIntermBinary *binaryNode)
{
    ASSERT(binaryNode->getOp() == TOperator::EOpIndexDirectStruct);
    TIntermTyped &leftNode  = *binaryNode->getLeft();
    const TType *binaryNodeType = &binaryNode->getType();

    const TStructure *structure = leftNode.getType().getStruct();
    ASSERT(structure);

    bool isInUniformAddressSpace =
        mUniformBlockMetadata->structsInUniformAddressSpace.count(structure->uniqueId().get());

    bool isUniformMatrixNeedingConversion = isInUniformAddressSpace && IsMatCx2(binaryNodeType);

    bool isUniformBoolNeedingConversion =
        isInUniformAddressSpace && binaryNode->getBasicType() == EbtBool;

    bool needsUnwrapping =
        ElementTypeNeedsUniformWrapperStruct(isInUniformAddressSpace, binaryNodeType);
    if (needsUnwrapping)
    {
        ASSERT(!isUniformMatrixNeedingConversion);

        mSink << MakeUnwrappingArrayConversionFunctionName(&binaryNode->getType()) << "(";
        // Make sure the conversion function referenced here is actually generated in the resulting
        // WGSL.
        mWGSLGenerationMetadataForUniforms->arrayElementTypesThatNeedUnwrappingConversions.insert(
            *binaryNodeType);
    }
    else if (isUniformMatrixNeedingConversion)
    {
        mSink << MakeMatCx2ConversionFunctionName(binaryNodeType) << "(";
        // Make sure the conversion function referenced here is actually generated in the resulting
        // WGSL.
        mWGSLGenerationMetadataForUniforms->outputMatCx2Conversion.insert(*binaryNodeType);
    }
    else if (isUniformBoolNeedingConversion)
    {
        // Should only trigger in case of a boolean not in an array.
        OutputUniformBoolOrBvecConversion(mSink, *binaryNodeType);
    }
    emitStructIndexNoUnwrapping(binaryNode);
    if (needsUnwrapping || isUniformMatrixNeedingConversion || isUniformBoolNeedingConversion)
    {
        mSink << ")";
    }
}

void OutputWGSLTraverser::emitStructIndexNoUnwrapping(TIntermBinary *binaryNode)
{
    ASSERT(binaryNode->getOp() == TOperator::EOpIndexDirectStruct);
    TIntermTyped &leftNode  = *binaryNode->getLeft();
    TIntermTyped &rightNode = *binaryNode->getRight();

    groupedTraverse(leftNode);
    mSink << ".";
    WriteNameOf(mSink, getDirectField(leftNode, rightNode), kUserVariableNamePrefix);
}

bool OutputWGSLTraverser::visitBinary(Visit, TIntermBinary *binaryNode)
{
    const TOperator op      = binaryNode->getOp();
    TIntermTyped &leftNode  = *binaryNode->getLeft();
    TIntermTyped &rightNode = *binaryNode->getRight();

    switch (op)
    {
        case TOperator::EOpIndexDirectStruct:
            emitStructIndex(binaryNode);
            break;
        case TOperator::EOpIndexDirectInterfaceBlock:
            UNREACHABLE();  // Interface blocks should have been converted into structs.
            break;
        case TOperator::EOpIndexDirect:
        case TOperator::EOpIndexIndirect:
            emitArrayIndex(leftNode, rightNode);
            break;

        default:
        {
            const TType &resultType = binaryNode->getType();
            const TType &leftType   = leftNode.getType();
            const TType &rightType  = rightNode.getType();

            const OperatorInfo opInfo =
                useOperatorAndGetInfo(binaryNode, op, resultType, &leftType, &rightType, nullptr);

            if (opInfo.wgslWrapperFn)
            {
                mSink << opInfo.wgslWrapperFn->prefix;
            }

            auto emitArgList = [&]() {
                leftNode.traverse(this);
                mSink << ", ";
                rightNode.traverse(this);
            };

            // x * y, x ^ y, etc.
            if (opInfo.IsSymbolicOperator())
            {
                groupedTraverse(leftNode);
                mSink << " " << opInfo.opName << " ";
                groupedTraverse(rightNode);
            }
            else if (opInfo.wgslWrapperFn)
            {
                // Any necessary parentheses should be contained in opInfo.wgslWrapperFn->prefix and
                // opInfo.wgslWrapperFn->suffix.
                emitArgList();
            }
            // E.g. builtin function calls
            else
            {
                mSink << opInfo.opName << "(";
                emitArgList();
                mSink << ")";
            }

            if (opInfo.wgslWrapperFn)
            {
                mSink << opInfo.wgslWrapperFn->suffix;
            }
        }
    }

    return false;
}

bool OutputWGSLTraverser::visitUnary(Visit, TIntermUnary *unaryNode)
{
    const TOperator op      = unaryNode->getOp();
    const TType &resultType = unaryNode->getType();

    TIntermTyped &arg    = *unaryNode->getOperand();
    const TType &argType = arg.getType();

    const OperatorInfo opInfo =
        useOperatorAndGetInfo(unaryNode, op, resultType, &argType, nullptr, nullptr);

    if (opInfo.wgslWrapperFn)
    {
        mSink << opInfo.wgslWrapperFn->prefix;
    }

    // Examples: -x, ~x, ~x
    if (opInfo.IsSymbolicOperator())
    {
        if (!opInfo.isPostfix)
        {
            mSink << opInfo.opName;
        }
        groupedTraverse(arg);
        if (opInfo.isPostfix)
        {
            mSink << opInfo.opName;
        }
    }
    else
    {
        mSink << opInfo.opName << "(";
        arg.traverse(this);
        mSink << ")";
    }

    if (opInfo.wgslWrapperFn)
    {
        mSink << opInfo.wgslWrapperFn->suffix;
    }

    return false;
}

bool OutputWGSLTraverser::visitTernary(Visit, TIntermTernary *conditionalNode)
{
    // WGSL does not have a ternary. https://github.com/gpuweb/gpuweb/issues/3747
    // The select() builtin is not short circuiting. Maybe we can get if () {} else {} as an
    // expression, which would also solve the comma operator problem.
    // TODO(anglebug.com/42267100): as mentioned above this is not correct if the operands have side
    // effects. Even if they don't have side effects it could have performance implications.
    // It also doesn't work with all types that ternaries do, e.g. arrays or structs.
    mSink << "select(";
    groupedTraverse(*conditionalNode->getFalseExpression());
    mSink << ", ";
    groupedTraverse(*conditionalNode->getTrueExpression());
    mSink << ", ";
    groupedTraverse(*conditionalNode->getCondition());
    mSink << ")";

    return false;
}

bool OutputWGSLTraverser::visitIfElse(Visit, TIntermIfElse *ifThenElseNode)
{
    TIntermTyped &condNode = *ifThenElseNode->getCondition();
    TIntermBlock *thenNode = ifThenElseNode->getTrueBlock();
    TIntermBlock *elseNode = ifThenElseNode->getFalseBlock();

    mSink << "if (";
    condNode.traverse(this);
    mSink << ")";

    if (thenNode)
    {
        mSink << "\n";
        thenNode->traverse(this);
    }
    else
    {
        mSink << " {}";
    }

    if (elseNode)
    {
        mSink << "\n";
        emitIndentation();
        mSink << "else\n";
        elseNode->traverse(this);
    }

    return false;
}

bool OutputWGSLTraverser::visitSwitch(Visit, TIntermSwitch *switchNode)
{
    TIntermBlock &stmtList = *switchNode->getStatementList();

    emitIndentation();
    mSink << "switch ";
    switchNode->getInit()->traverse(this);
    mSink << "\n";

    emitOpenBrace();

    // TODO(anglebug.com/42267100): Case statements that fall through need to combined into a single
    // case statement with multiple labels.

    const size_t stmtCount = stmtList.getChildCount();
    bool inCaseList        = false;
    bool hasDefault        = false;
    size_t currStmt        = 0;
    while (currStmt < stmtCount)
    {
        TIntermNode &stmtNode = *stmtList.getChildNode(currStmt);
        TIntermCase *caseNode = stmtNode.getAsCaseNode();
        if (caseNode)
        {
            if (inCaseList)
            {
                mSink << ", ";
            }
            else
            {
                emitIndentation();
                mSink << "case ";
                inCaseList = true;
            }
            caseNode->traverse(this);
            hasDefault = hasDefault || !caseNode->hasCondition();

            // Process the next statement.
            currStmt++;
        }
        else
        {
            // The current statement is not a case statement, end the current case list and emit all
            // the code until the next case statement. WGSL requires braces around the case
            // statement's code.
            ASSERT(inCaseList);
            inCaseList = false;
            mSink << ":\n";

            // Count the statements until the next case (or the end of the switch) and emit them as
            // a block. This assumes that the current statement list will never fallthrough to the
            // next case statement.
            size_t nextCaseStmt = currStmt + 1;
            for (;
                 nextCaseStmt < stmtCount && !stmtList.getChildNode(nextCaseStmt)->getAsCaseNode();
                 nextCaseStmt++)
            {
            }
            auto stmtListView = ANGLE_UNSAFE_TODO(angle::Span<TIntermNode *>(
                &stmtList.getSequence()->at(currStmt), nextCaseStmt - currStmt));
            emitBlock(stmtListView);
            mSink << "\n";

            // Skip to the next case statement.
            currStmt = nextCaseStmt;
        }
    }

    // WGSL requires a switch to have exactly one default clause. A GLSL switch without one runs no
    // statement when no case matches (GLSL ES 3.00 specification, section 6.2), as an empty default
    // clause does.
    if (!hasDefault)
    {
        emitIndentation();
        mSink << "case default:\n";
        emitOpenBrace();
        emitCloseBrace();
        mSink << "\n";
    }

    emitCloseBrace();

    return false;
}

bool OutputWGSLTraverser::visitCase(Visit, TIntermCase *caseNode)
{
    // "case" will have been emitted in the visitSwitch() override.

    if (caseNode->hasCondition())
    {
        TIntermTyped *condExpr = caseNode->getCondition();
        condExpr->traverse(this);
    }
    else
    {
        mSink << "default";
    }

    return false;
}

void OutputWGSLTraverser::emitFunctionReturn(const TFunction &func)
{
    const TType &returnType = func.getReturnType();
    if (returnType.getBasicType() == EbtVoid)
    {
        return;
    }
    mSink << " -> ";
    emitType(returnType);
}

void OutputWGSLTraverser::emitFunctionName(const TFunction &func)
{
    // As of Apr 2024, WGSL function overloads are "not coming soon"
    // (https://github.com/gpuweb/gpuweb/issues/876).
    // As of Sept 2025, WESL is working on overloads:
    // https://github.com/wgsl-tooling-wg/wesl-spec/issues/58.
    // So, append the symbol's ID to the overloaded functions..
    if (mOverloadedFunctions->contains(func.uniqueId()))
    {
        mSink << "ANGLEfunc" << func.uniqueId().get();
    }
    WriteNameOf(mSink, func, kUserVariableNamePrefix);
}

void OutputWGSLTraverser::emitFunctionSignature(const TFunction &func)
{
    mSink << "fn ";

    emitFunctionName(func);
    mSink << "(";

    bool emitComma          = false;
    const size_t paramCount = func.getParamCount();
    for (size_t i = 0; i < paramCount; ++i)
    {
        if (emitComma)
        {
            mSink << ", ";
        }
        emitComma = true;

        const TVariable &param = *func.getParam(i);
        emitFunctionParameter(func, param);
    }

    mSink << ")";

    emitFunctionReturn(func);
}

void OutputWGSLTraverser::emitFunctionParameter(const TFunction &func, const TVariable &param)
{
    // TODO(anglebug.com/42267100): function parameters are immutable and will need to be renamed if
    // they are mutated.
    EmitVariableDeclarationConfig evdConfig;
    evdConfig.isParameter = true;
    // WGSL requires a name, so use the one name() generates for a nameless parameter.
    const SymbolType symbolType =
        param.symbolType() == SymbolType::Empty ? SymbolType::AngleInternal : param.symbolType();
    emitVariableDeclaration({symbolType, param.name(), param.getType()}, evdConfig);
}

void OutputWGSLTraverser::visitFunctionPrototype(TIntermFunctionPrototype *funcProtoNode)
{
    // WGSL does not need function prototypes at all. Functions can be declared out of order.
}

bool OutputWGSLTraverser::visitFunctionDefinition(Visit, TIntermFunctionDefinition *funcDefNode)
{
    const TFunction &func = *funcDefNode->getFunction();
    TIntermBlock &body    = *funcDefNode->getBody();

    emitIndentation();
    emitFunctionSignature(func);
    mSink << "\n";
    body.traverse(this);

    return false;
}

void OutputWGSLTraverser::emitTextureBuiltin(const TOperator op,
                                             const TIntermSequence &args,
                                             const TFunction &function)
{

    ASSERT(BuiltInGroup::IsTexture(op));

    // The index in the GLSL function's argument list of each particular argument, e.g. bias.
    // `bias`, `lod`, `offset`, and `P` (the coordinates) are the common arguments to most texture
    // functions.
    size_t biasIndex   = 0;
    size_t lodIndex    = 0;
    size_t offsetIndex = 0;
    size_t pIndex      = 0;
    // The offset of texelFetchOffset(), which is added to the coordinates.
    size_t texelOffsetIndex = 0;

    size_t dpdxIndex = 0;
    size_t dpdyIndex = 0;

    // TODO(anglebug.com/389145696): These are probably incorrect translations when sampling from
    // integer or unsigned integer samplers. Using texture() with a usampler
    // is similar to using texelFetch(), except wrap modes are respected. Possibly, the correct mip
    // levels are also selected.

    // The name of the equivalent texture function in WGSL.
    ImmutableString wgslFunctionName("");
    // GLSL stuffs 1, 2, or 3 arguments into a single vector. These represent the swizzles necessary
    // for extracting each argument from P to pass to the appropriate WGSL function.
    ImmutableString coordsSwizzle("");
    ImmutableString arrayIndexSwizzle("");
    ImmutableString depthRefSwizzle("");
    // For the projection forms of the texture builtins, the last coordinate will divide the other
    // three. This is just a swizzle for the last coordinate if the builtin call includes
    // projection.
    ImmutableString projectionDivisionSwizzle("");

    ImmutableString wgslTextureVarName("");
    ImmutableString wgslSamplerVarName("");

    constexpr std::string_view k2DCoordsSwizzle = ".xy";
    constexpr std::string_view k3DCoordsSwizzle = ".xyz";

    constexpr std::string_view kPossibleElems = "xyzw";

    // MonomorphizeUnsupportedFunctions() and RewriteStructSamplers() ensure that this is a
    // reference to a global sampler, or to an element of a global array of samplers, which has a
    // WGSL sampler and texture of its own (see OutputUniformBlocksAndSamplers()).
    ImmutableString samplerName("");
    if (TIntermSymbol *samplerNode = args[0]->getAsSymbolNode())
    {
        samplerName = samplerNode->getName();
    }
    else if (TIntermBinary *indexNode = args[0]->getAsBinaryNode())
    {
        TIntermSymbol *arrayNode                 = indexNode->getLeft()->getAsSymbolNode();
        const TIntermConstantUnion *constantNode = indexNode->getRight()->getAsConstantUnion();
        // GLSL ES 3.00 section 4.1.7.1 allows only constant integral expressions as the indices of
        // arrays of samplers, but GLSL ES 1.00 appendix A allows constant-index-expressions, which
        // include the loop indices. As WGSL can't index textures and samplers, the function of
        // such an index is the selection of the function of each element:
        //
        //     select(select(f(s[0]), f(s[1]), i == 1), f(s[2]), i == 2)
        //
        // which evaluates the arguments once for each element. Constant-index-expressions have no
        // side effects, but the other arguments can.
        if (indexNode->getOp() == EOpIndexIndirect && arrayNode)
        {
            const bool argsHaveSideEffects =
                std::any_of(args.begin() + 1, args.end(),
                            [](TIntermNode *arg) { return arg->getAsTyped()->hasSideEffects(); });
            if (argsHaveSideEffects || indexNode->getRight()->hasSideEffects())
            {
                markUnhandled(function.name().data());
                mSink << "TODO_UNHANDLED_TEXTURE_FUNCTION()";
                return;
            }
            const unsigned int arraySize = arrayNode->getType().getOutermostArraySize();
            const char *indexSuffix = indexNode->getRight()->getBasicType() == EbtUInt ? "u" : "i";
            for (unsigned int i = 1; i < arraySize; ++i)
            {
                mSink << "select(";
            }
            for (unsigned int i = 0; i < arraySize; ++i)
            {
                TIntermSequence elementArgs(args.begin(), args.end());
                elementArgs[0] = new TIntermBinary(EOpIndexDirect, arrayNode->deepCopy(),
                                                   CreateIndexNode(static_cast<int>(i)));
                emitTextureBuiltin(op, elementArgs, function);
                if (i != 0)
                {
                    mSink << ", (";
                    indexNode->getRight()->traverse(this);
                    mSink << ") == " << i << indexSuffix << ")";
                }
                if (i + 1 != arraySize)
                {
                    mSink << ", ";
                }
            }
            return;
        }
        if (indexNode->getOp() == EOpIndexDirect && arrayNode && constantNode)
        {
            const TConstantUnion &index = *constantNode->getConstantValue();
            samplerName                 = BuildConcatenatedImmutableString(
                arrayNode->getName(), kSamplerArrayElementSeparator,
                index.getType() == EbtUInt ? index.getUConst()
                                           : static_cast<unsigned int>(index.getIConst()));
        }
    }
    if (samplerName.empty())
    {
        markUnhandled(function.name().data());
        mSink << "TODO_UNHANDLED_TEXTURE_FUNCTION()";
        return;
    }
    TBasicType samplerType = args[0]->getAsTyped()->getType().getBasicType();
    ASSERT(IsSampler(samplerType));

    if (IsIntegerSamplerWithoutWgslSampler(samplerType) && op != EOpTextureSize &&
        op != EOpTexelFetch && op != EOpTexelFetchOffset)
    {
        emitIntegerTextureBuiltin(op, args, samplerName, samplerType, function);
        return;
    }

    bool isProj       = false;
    bool useLevelZero = false;

    auto setWgslTextureVarName = [&]() {
        wgslTextureVarName = BuildConcatenatedImmutableString(kAngleTexturePrefix, samplerName);
    };

    auto setWgslSamplerVarName = [&]() {
        wgslSamplerVarName = BuildConcatenatedImmutableString(kAngleSamplerPrefix, samplerName);
    };

    auto setTextureSampleFunctionNameFromBias = [&]() {
        // Vertex shaders can't compute an implicit LOD, so use an explicit LOD of 0.
        const bool isFragmentShader = mShaderType == GL_FRAGMENT_SHADER;
        ASSERT(isFragmentShader || biasIndex == 0);
        if (IsShadowSampler(samplerType))
        {
            if (biasIndex != 0)
            {
                // TODO(anglebug.com/389145696): WGSL doesn't support using bias with shadow
                // samplers.
                UNIMPLEMENTED();
                wgslFunctionName = ImmutableString("TODO_CANNOT_USE_BIAS_WITH_SHADOW_SAMPLER");
            }
            else
            {
                wgslFunctionName = ImmutableString(isFragmentShader ? "textureSampleCompare"
                                                                    : "textureSampleCompareLevel");
            }
        }
        else
        {
            if (!isFragmentShader)
            {
                wgslFunctionName = ImmutableString("textureSampleLevel");
                useLevelZero     = true;
            }
            else if (biasIndex == 0)
            {
                wgslFunctionName = ImmutableString("textureSample");
            }
            else
            {

                wgslFunctionName = ImmutableString("textureSampleBias");
            }
        }
    };

    switch (op)
    {
        case EOpTextureSize:
        {
            // ESSL 3.00 section 8.8 and the OpenGL ES 3.0 specification, section 2.12.9.3:
            // textureSize() returns the size of the level base + lod of the texture as an ivecN,
            // with the number of layers last for the array textures.
            // WGSL textureDimensions() returns the size of the level lod of the texture view as a
            // u32 or vecN<u32>, without the layers, which textureNumLayers() returns. The backend
            // binds the views that start at the base level of the texture.
            ASSERT(args.size() == 2);
            setWgslTextureVarName();
            const bool isArray = IsSampler2DArray(samplerType);
            emitType(function.getReturnType());
            mSink << "(";
            if (isArray)
            {
                mSink << "vec2<i32>(";
            }
            mSink << "textureDimensions(" << wgslTextureVarName << ", ";
            args[1]->traverse(this);
            mSink << ")";
            if (isArray)
            {
                mSink << "), i32(textureNumLayers(" << wgslTextureVarName << "))";
            }
            mSink << ")";
            return;
        }

        case EOpTexelFetchOffset:
        case EOpTexelFetch:
        {
            // ESSL 3.00 section 8.8: texelFetch() takes the array layer from the last component of
            // P for the array forms, and texelFetchOffset() adds the offset to the texel
            // coordinates, but not to the layer, as textureOffset() does. WGSL textureLoad() takes
            // the array layer as an argument of its own, and has no offset argument
            // (https://www.w3.org/TR/WGSL/#textureload).
            pIndex   = 1;
            lodIndex = 2;
            if (args.size() == 4)
            {
                texelOffsetIndex = 3;
            }
            ASSERT(args.size() == 3 || args.size() == 4);

            if (IsSampler2DArray(samplerType))
            {
                coordsSwizzle = ImmutableString(k2DCoordsSwizzle.data(), k2DCoordsSwizzle.size());
                arrayIndexSwizzle = ImmutableString(".z");
            }

            wgslFunctionName = ImmutableString("textureLoad");
            setWgslTextureVarName();
        }
        break;

        // texture() use to be split into texture2D() and textureCube(). WGSL matches GLSL 3.0 and
        // combines them.
        case EOpTextureProj:
        case EOpTexture2DProj:
        case EOpTextureProjBias:
        case EOpTexture2DProjBias:
            isProj = true;
            [[fallthrough]];
        case EOpTexture:
        case EOpTexture2D:
        case EOpTextureCube:
        case EOpTextureBias:
        case EOpTexture2DBias:
        case EOpTextureCubeBias:
        {
            pIndex = 1;
            if (args.size() == 3)
            {
                biasIndex = 2;
            }
            ASSERT(args.size() == 2 || args.size() == 3);

            setTextureSampleFunctionNameFromBias();
            setWgslTextureVarName();
            setWgslSamplerVarName();
        }
        break;

        case EOpTextureProjLod:
        case EOpTextureProjLodOffset:
        case EOpTexture2DProjLodVS:
        case EOpTexture2DProjLodEXTFS:
            isProj = true;
            [[fallthrough]];
        case EOpTextureLod:
        case EOpTexture2DLodVS:
        case EOpTextureCubeLodVS:
        case EOpTexture2DLodEXTFS:
        case EOpTextureCubeLodEXTFS:
        case EOpTextureLodOffset:
        {
            pIndex   = 1;
            lodIndex = 2;
            if (args.size() == 4)
            {
                offsetIndex = 3;
            }
            ASSERT(args.size() == 3 || args.size() == 4);

            if (IsShadowSampler(samplerType))
            {
                // TODO(anglebug.com/389145696): WGSL may not support explicit LOD with shadow
                // samplers. textureSampleCompareLevel() only uses mip level 0.
                UNIMPLEMENTED();
                wgslFunctionName =
                    ImmutableString("TODO_CANNOT_USE_EXPLICIT_LOD_WITH_SHADOW_SAMPLER");
            }
            else
            {
                wgslFunctionName = ImmutableString("textureSampleLevel");
            }
            setWgslTextureVarName();
            setWgslSamplerVarName();
        }
        break;

        case EOpTextureProjOffset:
        case EOpTextureProjOffsetBias:
            isProj = true;
            [[fallthrough]];
        case EOpTextureOffset:
        case EOpTextureOffsetBias:
        {
            pIndex      = 1;
            offsetIndex = 2;
            if (args.size() == 4)
            {
                biasIndex = 3;
            }
            ASSERT(args.size() == 3 || args.size() == 4);

            setTextureSampleFunctionNameFromBias();
            setWgslTextureVarName();
            setWgslSamplerVarName();
        }
        break;

        // texture2DGradEXT(), texture2DProjGradEXT() and textureCubeGradEXT() of
        // EXT_shader_texture_lod are textureGrad() and textureProjGrad() of ESSL 1.00.
        case EOpTextureProjGrad:
        case EOpTextureProjGradOffset:
        case EOpTexture2DProjGradEXT:
            isProj = true;
            [[fallthrough]];
        case EOpTextureGrad:
        case EOpTextureGradOffset:
        case EOpTexture2DGradEXT:
        case EOpTextureCubeGradEXT:
        {
            pIndex    = 1;
            dpdxIndex = 2;
            dpdyIndex = 3;
            if (args.size() == 5)
            {
                offsetIndex = 4;
            }
            ASSERT(args.size() == 4 || args.size() == 5);

            if (IsShadowSampler(samplerType))
            {
                // TODO(anglebug.com/389145696): WGSL may not support explicit gradients with shadow
                // samplers.
                UNIMPLEMENTED();
                wgslFunctionName =
                    ImmutableString("TODO_CANNOT_USE_EXPLICIT_GRAD_WITH_SHADOW_SAMPLER");
            }
            else
            {
                wgslFunctionName = ImmutableString("textureSampleGrad");
            }
            setWgslTextureVarName();
            setWgslSamplerVarName();
        }
        break;

        default:
            markUnhandled(function.name().data());
            mSink << "TODO_UNHANDLED_TEXTURE_FUNCTION()";
            return;
    }

    mSink << wgslFunctionName << "(";

    ASSERT(!wgslTextureVarName.empty());
    mSink << wgslTextureVarName;

    if (!wgslSamplerVarName.empty())
    {
        mSink << ", " << wgslSamplerVarName;

        // If using a projection division, set the swizzle that extracts the last argument from the
        // p vector.
        if (isProj)
        {
            ASSERT(pIndex == 1);
            const uint8_t vecSize = args[pIndex]->getAsTyped()->getNominalSize();
            ASSERT(vecSize == 3 || vecSize == 4);
            projectionDivisionSwizzle =
                BuildConcatenatedImmutableString('.', kPossibleElems[vecSize - 1]);
        }

        // If sampling from an array, set the swizzle that extracts the array layer number from the
        // p vector.
        if (IsSampler2DArray(samplerType))
        {
            arrayIndexSwizzle = ImmutableString(".z");
        }

        // If sampling from a shadow samplers, set the swizzle that extracts the D_ref argument from
        // the p vector.
        if (IsShadowSampler(samplerType))
        {
            size_t elemIndex = 0;
            if (IsSampler2D(samplerType))
            {
                elemIndex = 2;
            }
            else if (IsSampler2DArray(samplerType) || IsSampler3D(samplerType) ||
                     IsSamplerCube(samplerType))
            {
                elemIndex = 3;
            }

            depthRefSwizzle = BuildConcatenatedImmutableString('.', kPossibleElems[elemIndex]);
        }

        // Finally, set the swizzle for extracting coordinates from the p vector.
        if (IsSampler2D(samplerType) || IsSampler2DArray(samplerType))
        {
            coordsSwizzle = ImmutableString(k2DCoordsSwizzle.data(), k2DCoordsSwizzle.size());
        }
        else if (IsSampler3D(samplerType) || IsSamplerCube(samplerType))
        {
            coordsSwizzle = ImmutableString(k3DCoordsSwizzle.data(), k3DCoordsSwizzle.size());
        }
    }

    // TODO(anglebug.com/389145696): traversing the pArg multiple times is an error if it ever
    // contains side effects (e.g. a function call). There is also a problem if this traverses
    // function arguments in a different order, arguments with side effects that effect arguments
    // that come later may be reordered incorrectly. ESSL specs defined function argument evaluation
    // as left-to-right.
    auto traversePArg = [&]() {
        mSink << "(";
        ASSERT(pIndex != 0);
        args[pIndex]->traverse(this);
        mSink << ")";
    };

    auto outputProjectionDivisionIfNecessary = [&]() {
        if (projectionDivisionSwizzle.empty())
        {
            return;
        }
        mSink << " / ";
        traversePArg();
        mSink << projectionDivisionSwizzle;
    };

    // The arguments to the WGSL function always appear in a certain (partial) order, so output them
    // in that order.
    //
    // The order is always
    // - texture
    // - sampler
    // - coordinates
    // - array layer index
    // - depth_ref, bias, explicit level of detail (never appear together)
    // - dfdx
    // - dfdy
    // - offset
    //
    // See the texture builtin functions in the WGSL spec:
    // https://www.w3.org/TR/WGSL/#texture-builtin-functions
    //
    // For example
    // @must_use fn textureSampleLevel(t: texture_2d_array<f32>,
    //                             s: sampler,
    //                             coords: vec2<f32>,
    //                             array_index: A,
    //                             level: f32,
    //                             offset: vec2<i32>) -> vec4<f32>

    if (pIndex != 0)
    {
        mSink << ", ";
        traversePArg();
        mSink << coordsSwizzle;
        outputProjectionDivisionIfNecessary();
        if (texelOffsetIndex != 0)
        {
            mSink << " + (";
            args[texelOffsetIndex]->traverse(this);
            mSink << ")";
        }
    }

    if (!arrayIndexSwizzle.empty())
    {
        mSink << ", i32(";
        if (wgslSamplerVarName.empty())
        {
            // texelFetch(): the layer is already an integer.
            traversePArg();
            mSink << arrayIndexSwizzle;
        }
        else
        {
            // ES 3.0 section 3.8.10: the layer is max(0, min(d - 1, floor(r + 0.5))). WGSL round()
            // rounds half to even, and i32() truncates toward zero. WGSL clamps the array index
            // of textureSample*() too, but clamping before the conversion does not depend on how
            // the implementation converts values outside the range of i32.
            mSink << "clamp(floor(";
            traversePArg();
            mSink << arrayIndexSwizzle << " + 0.5f), 0.0f, f32(textureNumLayers("
                  << wgslTextureVarName << ") - 1))";
        }
        mSink << ")";
    }

    if (!depthRefSwizzle.empty())
    {
        mSink << ", ";
        traversePArg();
        mSink << depthRefSwizzle;
        outputProjectionDivisionIfNecessary();
    }

    if (biasIndex != 0)
    {
        mSink << ", ";
        args[biasIndex]->traverse(this);
    }

    if (lodIndex != 0)
    {
        mSink << ", ";
        args[lodIndex]->traverse(this);
    }
    else if (useLevelZero)
    {
        mSink << ", 0.0f";
    }

    if (dpdxIndex != 0)
    {
        mSink << ", ";
        args[dpdxIndex]->traverse(this);
    }

    if (dpdyIndex != 0)
    {
        mSink << ", ";
        args[dpdyIndex]->traverse(this);
    }

    if (offsetIndex != 0)
    {
        mSink << ", ";
        // Both GLSL and WGSL require this to be a const expression.
        args[offsetIndex]->traverse(this);
    }

    mSink << ")";
}

void OutputWGSLTraverser::emitIntegerTextureBuiltin(const TOperator op,
                                                    const TIntermSequence &args,
                                                    const ImmutableString &samplerName,
                                                    TBasicType samplerType,
                                                    const TFunction &function)
{
    // The OpenGL ES 3.0 specification, sections 3.8.9 and 3.8.10, samples the textures of integer
    // formats with the wrap modes and the levels of the sampler, but WGSL can only load their
    // texels (https://www.w3.org/TR/WGSL/#textureload). A function of the prelude selects the
    // texel with the state of the sampler, its element of ANGLE_integerSamplerParams, and loads
    // it. Its arguments are those of the GLSL function, in their order, so that each is evaluated
    // once, from left to right.
    IntegerTextureFunction integerFunction = {};
    integerFunction.samplerType            = samplerType;

    const bool isFragmentShader = mShaderType == GL_FRAGMENT_SHADER;
    const IntegerTextureLod implicitLod =
        isFragmentShader ? IntegerTextureLod::Implicit : IntegerTextureLod::BaseLevel;
    bool isProj = false;
    switch (op)
    {
        case EOpTextureProj:
        case EOpTextureProjBias:
            isProj = true;
            [[fallthrough]];
        case EOpTexture:
        case EOpTextureBias:
            ASSERT(args.size() == 2 || args.size() == 3);
            integerFunction.lod = args.size() == 3 ? IntegerTextureLod::Bias : implicitLod;
            break;

        case EOpTextureProjOffset:
        case EOpTextureProjOffsetBias:
            isProj = true;
            [[fallthrough]];
        case EOpTextureOffset:
        case EOpTextureOffsetBias:
            ASSERT(args.size() == 3 || args.size() == 4);
            integerFunction.lod       = args.size() == 4 ? IntegerTextureLod::Bias : implicitLod;
            integerFunction.hasOffset = true;
            break;

        case EOpTextureProjLod:
        case EOpTextureProjLodOffset:
            isProj = true;
            [[fallthrough]];
        case EOpTextureLod:
        case EOpTextureLodOffset:
            ASSERT(args.size() == 3 || args.size() == 4);
            integerFunction.lod       = IntegerTextureLod::Explicit;
            integerFunction.hasOffset = args.size() == 4;
            break;

        case EOpTextureProjGrad:
        case EOpTextureProjGradOffset:
            isProj = true;
            [[fallthrough]];
        case EOpTextureGrad:
        case EOpTextureGradOffset:
            ASSERT(args.size() == 4 || args.size() == 5);
            integerFunction.lod       = IntegerTextureLod::Grad;
            integerFunction.hasOffset = args.size() == 5;
            break;

        default:
            markUnhandled(function.name().data());
            mSink << "TODO_UNHANDLED_TEXTURE_FUNCTION()";
            return;
    }
    if (isProj)
    {
        integerFunction.projSize = args[1]->getAsTyped()->getNominalSize();
        ASSERT(integerFunction.projSize == 3 || integerFunction.projSize == 4);
    }

    mSink << mPrelude->integerTextureFunction(integerFunction) << "(" << kAngleTexturePrefix
          << samplerName << ", " << kIntegerSamplerParamsVarName << "[" << kAngleSamplerIndexPrefix
          << samplerName << "]";
    for (size_t argIndex = 1; argIndex < args.size(); ++argIndex)
    {
        mSink << ", ";
        args[argIndex]->traverse(this);
    }
    mSink << ")";
}

namespace
{
// A run of the components of an argument of a constructor: the components [first, first + count)
// of the column `column` of a matrix argument, or of a vector or scalar argument, whose column is
// 0.
struct ConstructorArgComponents
{
    size_t arg;
    uint8_t column;
    uint8_t first;
    uint8_t count;
};

uint8_t GetColumnCount(const TType &type)
{
    return type.isMatrix() ? type.getCols() : 1;
}

uint8_t GetColumnSize(const TType &type)
{
    return type.isMatrix() ? type.getRows() : type.getNominalSize();
}

// Whether an expression is cheap and has no side effects, so that it can be evaluated more than
// once.
bool CanEvaluateMoreThanOnce(TIntermTyped *node)
{
    if (node->getAsSymbolNode() != nullptr || node->getAsConstantUnion() != nullptr)
    {
        return true;
    }
    if (TIntermSwizzle *swizzle = node->getAsSwizzleNode())
    {
        return CanEvaluateMoreThanOnce(swizzle->getOperand());
    }
    if (TIntermBinary *binary = node->getAsBinaryNode())
    {
        switch (binary->getOp())
        {
            case EOpIndexDirect:
            case EOpIndexDirectStruct:
            case EOpIndexDirectInterfaceBlock:
                return CanEvaluateMoreThanOnce(binary->getLeft());
            default:
                return false;
        }
    }
    return false;
}

const char *GetWgslScalarTypeName(TBasicType type)
{
    switch (type)
    {
        case EbtFloat:
            return "f32";
        case EbtInt:
            return "i32";
        case EbtUInt:
            return "u32";
        case EbtBool:
            return "bool";
        default:
            UNREACHABLE();
            return "";
    }
}
}  // namespace

// GLSL ES 3.00 section 5.4.2 (and GLSL ES 1.00 section 5.4.2) constructs a scalar from the first
// component of its argument, a vector or a matrix from the components of its arguments in order,
// each converted to the component type of the constructed type, a vector from a single scalar by
// replicating it, and a matrix from a single scalar on the diagonal, or from a single matrix with
// the identity for the components that the matrix doesn't have. The last argument can have more
// components than needed. The WGSL constructors (https://www.w3.org/TR/WGSL/#value-constructor-
// builtin-function) take components of the constructed component type only, a vector the
// scalars and vectors of its components, or a single vector of another component type, and a
// matrix all its scalars or all its columns, or a single matrix of the same size. This emits the
// WGSL constructor with each run of components of an argument converted to the component type. If
// an argument that is not cheap to evaluate is referenced more than once, the constructor is a
// call of a helper function that takes the arguments as parameters.
void OutputWGSLTraverser::emitConstructor(const TType &type, const TIntermSequence &args)
{
    const TBasicType basicType = type.getBasicType();
    const char *scalarTypeName = GetWgslScalarTypeName(basicType);

    // The runs of components of the arguments, for each vector of the result: the result, or each
    // column of a matrix. A scalar result has a single vector of one component.
    std::vector<std::vector<ConstructorArgComponents>> vectors;
    // The components of the vectors of a matrix constructed from a single scalar or matrix that
    // are not from the argument, which are 0, or 1 on the diagonal.
    bool fillWithIdentity = false;

    const TType &arg0Type = args[0]->getAsTyped()->getType();
    const uint8_t columns = GetColumnCount(type);
    const uint8_t rows    = type.isScalar() ? 1 : GetColumnSize(type);
    if (!type.isMatrix() && args.size() == 1 && arg0Type.isScalar() && type.isVector())
    {
        // A vector from a single scalar, which is replicated.
        vectors.push_back({{0, 0, 0, 1}});
    }
    else if (type.isMatrix() && args.size() == 1 && arg0Type.isMatrix() &&
             arg0Type.getCols() == columns && arg0Type.getRows() == rows)
    {
        // WGSL constructs a matrix from a matrix of the same size.
        WriteWgslType(mSink, type, {});
        groupedTraverse(*args[0]);
        return;
    }
    else if (type.isMatrix() && args.size() == 1 && (arg0Type.isScalar() || arg0Type.isMatrix()))
    {
        // A matrix from a single scalar, on the diagonal, or from a single matrix, with the
        // identity for the components that the matrix doesn't have.
        fillWithIdentity = true;
        for (uint8_t column = 0; column < columns; ++column)
        {
            if (arg0Type.isScalar())
            {
                vectors.push_back({{0, 0, 0, 1}});
            }
            else if (column < arg0Type.getCols())
            {
                vectors.push_back({{0, column, 0, std::min<uint8_t>(rows, arg0Type.getRows())}});
            }
            else
            {
                vectors.push_back({});
            }
        }
    }
    else
    {
        // The components of the arguments in order, from the first.
        size_t arg       = 0;
        uint8_t column   = 0;
        uint8_t consumed = 0;
        for (uint8_t vector = 0; vector < columns; ++vector)
        {
            vectors.emplace_back();
            uint8_t needed = rows;
            while (needed > 0)
            {
                ASSERT(arg < args.size());
                const TType &argType = args[arg]->getAsTyped()->getType();
                const uint8_t size   = GetColumnSize(argType);
                const uint8_t count  = std::min<uint8_t>(needed, size - consumed);
                vectors.back().push_back({arg, column, consumed, count});
                needed -= count;
                consumed += count;
                if (consumed == size)
                {
                    consumed = 0;
                    if (++column == GetColumnCount(argType))
                    {
                        column = 0;
                        ++arg;
                    }
                }
            }
        }
    }

    // Use a helper function if an argument that is not cheap to evaluate is referenced more than
    // once.
    std::vector<int> references(args.size(), 0);
    for (const std::vector<ConstructorArgComponents> &vector : vectors)
    {
        for (const ConstructorArgComponents &components : vector)
        {
            ++references[components.arg];
        }
    }
    bool useHelper = false;
    for (size_t arg = 0; arg < args.size(); ++arg)
    {
        useHelper =
            useHelper || (references[arg] > 1 && !CanEvaluateMoreThanOnce(args[arg]->getAsTyped()));
    }

    auto emitVectorType = [scalarTypeName](TInfoSinkBase &out, uint8_t size) {
        if (size == 1)
        {
            out << scalarTypeName;
        }
        else
        {
            out << "vec" << static_cast<int>(size) << "<" << scalarTypeName << ">";
        }
    };

    // Emits the constructor to `out`, with `emitArg` emitting each argument, in parentheses if
    // `grouped`.
    auto emitConstructorTo = [&](TInfoSinkBase &out,
                                 const std::function<void(size_t, bool)> &emitArg) {
        // Emits the run of components of an argument, converted to the component type.
        auto emitComponents = [&](const ConstructorArgComponents &components, bool convert) {
            const TType &argType = args[components.arg]->getAsTyped()->getType();
            const bool isWholeColumn =
                components.first == 0 && components.count == GetColumnSize(argType);
            convert = convert && argType.getBasicType() != basicType;
            if (convert)
            {
                emitVectorType(out, components.count);
                out << "(";
            }
            emitArg(components.arg, argType.isMatrix() || !isWholeColumn);
            if (argType.isMatrix())
            {
                out << "[" << static_cast<int>(components.column) << "]";
            }
            if (!isWholeColumn)
            {
                out << ".";
                for (uint8_t i = 0; i < components.count; ++i)
                {
                    out << "xyzw"[components.first + i];
                }
            }
            if (convert)
            {
                out << ")";
            }
        };

        // Emits a vector of the result.
        auto emitVector = [&](const std::vector<ConstructorArgComponents> &vector,
                              uint8_t vectorIndex, bool isResult) {
            if (fillWithIdentity)
            {
                // The components of the argument, and 0, or 1 on the diagonal, for the others.
                const uint8_t argComponents = vector.empty() ? 0 : vector[0].count;
                if (!arg0Type.isScalar() && argComponents == rows)
                {
                    emitComponents(vector[0], true);
                    return;
                }
                emitVectorType(out, rows);
                out << "(";
                for (uint8_t row = 0; row < rows; ++row)
                {
                    if (row != 0)
                    {
                        out << ", ";
                    }
                    if (arg0Type.isScalar() ? row == vectorIndex : row == 0 && argComponents > 0)
                    {
                        emitComponents(vector[0], true);
                        if (!arg0Type.isScalar())
                        {
                            row += argComponents - 1;
                        }
                    }
                    else
                    {
                        out << (row == vectorIndex && !arg0Type.isScalar() ? "1.0f" : "0.0f");
                    }
                }
                out << ")";
                return;
            }
            // A single run of all the components of the vector is converted by the constructor of
            // the vector, unless it is the column of a matrix, which needs a vector of float.
            const bool isSingleRun = vector.size() == 1 && vector[0].count == rows;
            if (isSingleRun && !isResult)
            {
                emitComponents(vector[0], true);
                return;
            }
            if (!isResult)
            {
                emitVectorType(out, rows);
            }
            out << "(";
            for (size_t i = 0; i < vector.size(); ++i)
            {
                if (i != 0)
                {
                    out << ", ";
                }
                emitComponents(vector[i], !isSingleRun);
            }
            out << ")";
        };

        WriteWgslType(out, type, {});
        const bool allArgsAreScalars = std::all_of(args.begin(), args.end(), [](TIntermNode *arg) {
            return arg->getAsTyped()->getType().isScalar();
        });
        if (type.isMatrix() && !fillWithIdentity && allArgsAreScalars)
        {
            // All the scalars of the matrix.
            out << "(";
            for (size_t arg = 0; arg < args.size(); ++arg)
            {
                if (arg != 0)
                {
                    out << ", ";
                }
                emitComponents({arg, 0, 0, 1}, true);
            }
            out << ")";
        }
        else if (type.isMatrix())
        {
            out << "(";
            for (uint8_t column = 0; column < columns; ++column)
            {
                if (column != 0)
                {
                    out << ", ";
                }
                emitVector(vectors[column], column, false);
            }
            out << ")";
        }
        else
        {
            emitVector(vectors[0], 0, true);
        }
    };

    if (!useHelper)
    {
        emitConstructorTo(mSink, [&](size_t arg, bool grouped) {
            if (grouped)
            {
                groupedTraverse(*args[arg]);
            }
            else
            {
                args[arg]->traverse(this);
            }
        });
        return;
    }

    // fn ANGLE_construct_N(p0 : T0, p1 : T1, ...) -> T { return T(...); }
    const int helper = mConstructorHelperCount++;
    mConstructorHelpers << "fn ANGLE_construct_" << helper << "(";
    for (size_t arg = 0; arg < args.size(); ++arg)
    {
        mConstructorHelpers << (arg == 0 ? "" : ", ") << "p" << arg << " : ";
        WriteWgslType(mConstructorHelpers, args[arg]->getAsTyped()->getType(), {});
    }
    mConstructorHelpers << ") -> ";
    WriteWgslType(mConstructorHelpers, type, {});
    mConstructorHelpers << "\n{\n  return ";
    emitConstructorTo(mConstructorHelpers,
                      [&](size_t arg, bool) { mConstructorHelpers << "p" << arg; });
    mConstructorHelpers << ";\n}\n\n";

    mSink << "ANGLE_construct_" << helper << "(";
    for (size_t arg = 0; arg < args.size(); ++arg)
    {
        if (arg != 0)
        {
            mSink << ", ";
        }
        args[arg]->traverse(this);
    }
    mSink << ")";
}

bool OutputWGSLTraverser::visitAggregate(Visit, TIntermAggregate *aggregateNode)
{
    const TIntermSequence &args = *aggregateNode->getSequence();
    const TFunction *callee     = aggregateNode->getFunction();  // Can be nullptr

    auto emitArgList = [&]() {
        mSink << "(";

        bool emitComma = false;
        for (size_t i = 0; i < args.size(); i++)
        {
            if (emitComma)
            {
                mSink << ", ";
            }
            emitComma = true;

            // If outparams, must pass a pointer.
            if (callee && IsParamOut(callee->getParam(i)->getType().getQualifier()))
            {
                mSink << "&";
            }
            args[i]->traverse(this);
        }

        mSink << ")";
    };

    const TType &retType = aggregateNode->getType();

    if (aggregateNode->isConstructor())
    {
        if (retType.isArray() || retType.getStruct() != nullptr)
        {
            emitType(retType);
            emitArgList();
        }
        else
        {
            emitConstructor(retType, args);
        }

        return false;
    }
    else
    {
        const TOperator op = aggregateNode->getOp();
        switch (op)
        {
            case TOperator::EOpCallFunctionInAST:
                emitFunctionName(*callee);
                emitArgList();
                return false;

            default:
                // There is one raw call currently and that is used to get a pointer to an l-value.
                if (op == EOpCallInternalRawFunction)
                {
                    ASSERT(callee->name() == "ANGLE_takePointer");
                    ASSERT(args.size() == 1);
                    mSink << "&";
                    groupedTraverse(*aggregateNode->getChildNode(0));
                    return false;
                }

                auto getArgType = [&](size_t index) -> const TType * {
                    if (index < args.size())
                    {
                        TIntermTyped *arg = args[index]->getAsTyped();
                        ASSERT(arg);
                        return &arg->getType();
                    }
                    return nullptr;
                };

                const TType *argType0 = getArgType(0);
                const TType *argType1 = getArgType(1);
                const TType *argType2 = getArgType(2);

                const OperatorInfo opInfo =
                    useOperatorAndGetInfo(aggregateNode, op, retType, argType0, argType1, argType2);

                if (opInfo.wgslWrapperFn)
                {
                    mSink << opInfo.wgslWrapperFn->prefix;
                }

                if (opInfo.IsSymbolicOperator())
                {
                    switch (args.size())
                    {
                        case 1:
                        {
                            TIntermNode &operandNode = *aggregateNode->getChildNode(0);
                            mSink << opInfo.opName;
                            groupedTraverse(operandNode);
                        }
                        break;

                        case 2:
                        {
                            // symbolic operators with 2 args are emitted with infix notation.
                            TIntermNode &leftNode  = *aggregateNode->getChildNode(0);
                            TIntermNode &rightNode = *aggregateNode->getChildNode(1);
                            groupedTraverse(leftNode);
                            mSink << " " << opInfo.opName << " ";
                            groupedTraverse(rightNode);
                        }
                        break;

                        default:
                            UNREACHABLE();
                            return false;
                    }
                }
                else
                {
                    // Rewrite the calls to sampler functions.
                    if (BuiltInGroup::IsTexture(op))
                    {
                        emitTextureBuiltin(op, args, *callee);
                        ASSERT(!opInfo.wgslWrapperFn.has_value());
                        return false;
                    }
                    // If the operator is not symbolic then it is a builtin that uses function call
                    // syntax: builtin(arg1, arg2, ..);
                    if (opInfo.opName == nullptr)
                    {
                        unhandledOperator(aggregateNode, op);
                    }
                    mSink << (opInfo.opName == nullptr ? "TODO_Operator" : opInfo.opName);
                    emitArgList();
                }

                if (opInfo.wgslWrapperFn)
                {
                    mSink << opInfo.wgslWrapperFn->suffix;
                }

                return false;
        }
    }
}

bool OutputWGSLTraverser::emitBlock(angle::Span<TIntermNode *> nodes)
{
    ASSERT(mIndentLevel >= -1);
    const bool isGlobalScope = mIndentLevel == -1;

    if (isGlobalScope)
    {
        ++mIndentLevel;
    }
    else
    {
        emitOpenBrace();
    }

    TIntermNode *prevStmtNode = nullptr;

    const size_t stmtCount = nodes.size();
    for (size_t i = 0; i < stmtCount; ++i)
    {
        TIntermNode &stmtNode = *nodes[i];

        if (isGlobalScope && prevStmtNode && (NewlinePad(*prevStmtNode) || NewlinePad(stmtNode)))
        {
            mSink << "\n";
        }
        const bool isCase = stmtNode.getAsCaseNode();
        mIndentLevel -= isCase;
        emitIndentation();
        mIndentLevel += isCase;
        if (!isGlobalScope && NeedsPhonyAssignment(stmtNode))
        {
            mSink << "_ = ";
        }
        stmtNode.traverse(this);
        if (RequiresSemicolonTerminator(stmtNode))
        {
            mSink << ";";
        }
        mSink << "\n";

        prevStmtNode = &stmtNode;
    }

    if (isGlobalScope)
    {
        ASSERT(mIndentLevel == 0);
        --mIndentLevel;
    }
    else
    {
        emitCloseBrace();
    }

    return false;
}

bool OutputWGSLTraverser::visitBlock(Visit, TIntermBlock *blockNode)
{
    return emitBlock(ANGLE_UNSAFE_TODO(
        angle::Span(blockNode->getSequence()->data(), blockNode->getSequence()->size())));
}

bool OutputWGSLTraverser::visitGlobalQualifierDeclaration(Visit,
                                                          TIntermGlobalQualifierDeclaration *)
{
    return false;
}

void OutputWGSLTraverser::emitStructDeclaration(const TType &type)
{
    ASSERT(type.getBasicType() == TBasicType::EbtStruct && type.isStructSpecifier());

    mSink << "struct ";
    emitBareTypeName(type);

    mSink << "\n";
    emitOpenBrace();

    const TStructure &structure = *type.getStruct();
    bool isInUniformAddressSpace =
        mUniformBlockMetadata->structsInUniformAddressSpace.count(structure.uniqueId().get()) != 0;

    bool alignTo16InUniformAddressSpace = true;
    for (const TField *field : structure.fields())
    {
        const TType *fieldType = field->type();

        emitIndentation();
        // If this struct is used in the uniform address space, it must obey the uniform address
        // space's layout constaints (https://www.w3.org/TR/WGSL/#address-space-layout-constraints).
        // WGSL's address space layout constraints nearly match std140, and the places they don't
        // are handled elsewhere.
        if (isInUniformAddressSpace)
        {
            // Here, the field must be aligned to 16 if:
            // 1. The field is a struct or array (note that matCx2 is represented as an array of
            // vec2)
            // 2. The previous field is a struct
            // 3. The field is the first in the struct (for convenience).
            if (field->type()->getStruct() || fieldType->isArray() || IsMatCx2(fieldType))
            {
                alignTo16InUniformAddressSpace = true;
            }
            if (IsMatCx2(fieldType))
            {
                mWGSLGenerationMetadataForUniforms->structsHaveMatCx2InUniforms = true;
            }
            if (alignTo16InUniformAddressSpace)
            {
                mSink << "@align(16) ";
            }

            // If this field is a struct, the next member should be aligned to 16.
            alignTo16InUniformAddressSpace = fieldType->getStruct();

            // If the field is an array whose stride is not aligned to 16, the element type must be
            // emitted with a wrapper struct. Record that the wrapper struct needs to be emitted.
            // Note that if the array element type is already of struct type, it doesn't need
            // another wrapper struct, it will automatically be aligned to 16 because its first
            // member is aligned to 16 (implemented above).
            if (ElementTypeNeedsUniformWrapperStruct(/*inUniformAddressSpace=*/true, fieldType))
            {
                TType innerType = *fieldType;
                innerType.toArrayElementType();
                // Multidimensional arrays not currently supported in uniforms in the WebGPU backend
                ASSERT(!innerType.isArray());
                mWGSLGenerationMetadataForUniforms->arrayElementTypesInUniforms.insert(innerType);
            }
        }

        // TODO(anglebug.com/42267100): emit qualifiers.
        EmitVariableDeclarationConfig evdConfig;
        evdConfig.typeConfig.addressSpace =
            isInUniformAddressSpace ? WgslAddressSpace::Uniform : WgslAddressSpace::NonUniform;
        emitVariableDeclaration({field->symbolType(), field->name(), *fieldType}, evdConfig);
        mSink << ",\n";
    }

    emitCloseBrace();
}

void OutputWGSLTraverser::emitVariableDeclaration(const VarDecl &decl,
                                                  const EmitVariableDeclarationConfig &evdConfig)
{
    const TBasicType basicType = decl.type.getBasicType();

    if ((decl.type.getQualifier() == EvqUniform || decl.type.getQualifier() == EvqBuffer) &&
        evdConfig.isGlobalScope)
    {
        // Uniforms/interface blocks are declared in a pre-pass, and don't need to be outputted
        // here.
        return;
    }

    if (basicType == TBasicType::EbtStruct && decl.type.isStructSpecifier())
    {
        // TODO(anglebug.com/42267100): in WGSL structs probably can't be declared in
        // function parameters or in uniform declarations or in variable declarations, or
        // anonymously either within other structs or within a variable declaration. Handle
        // these with the same AST pre-passes as other shader translators.
        ASSERT(!evdConfig.isParameter);
        emitStructDeclaration(decl.type);
        if (decl.symbolType != SymbolType::Empty)
        {
            mSink << " ";
            emitNameOf(decl);
        }
        return;
    }

    ASSERT(basicType == TBasicType::EbtStruct || decl.symbolType != SymbolType::Empty ||
           evdConfig.isParameter);

    if (evdConfig.isDeclaration)
    {
        // Pointers in WGSL must be declared with let.
        if (evdConfig.emitAsPointer)
        {
            mSink << "let";
        }
        else if (decl.type.getQualifier() == EvqConst)
        {
            mSink << "const";
        }
        else
        {
            mSink << "var";
            if (evdConfig.isGlobalScope)
            {
                if (decl.type.getQualifier() == EvqUniform)
                {
                    ASSERT(IsOpaqueType(decl.type.getBasicType()));
                    mSink << "<uniform>";
                }
                else
                {
                    mSink << "<private>";
                }
            }
        }
        mSink << " ";
    }
    else
    {
        ASSERT(!evdConfig.isGlobalScope);
    }

    if (decl.symbolType != SymbolType::Empty)
    {
        emitNameOf(decl);
    }
    mSink << " : ";

    bool isOutParam = evdConfig.isParameter && IsParamOut(decl.type.getQualifier());
    if (isOutParam)
    {
        // Arguments to outparams will always be function-local due to AST pre-passes.
        mSink << "ptr<function, ";
    }
    else if (evdConfig.emitAsPointer)
    {
        ASSERT(!evdConfig.isParameter);
        mSink << "ptr<" << StringForWgslPointerAddressSpace(evdConfig.emitAsPointer.value())
              << ", ";
    }

    WriteWgslType(mSink, decl.type, evdConfig.typeConfig);

    if (isOutParam || evdConfig.emitAsPointer)
    {
        mSink << ">";
    }
}

bool OutputWGSLTraverser::visitDeclaration(Visit, TIntermDeclaration *declNode)
{
    ASSERT(declNode->getChildCount() == 1);
    TIntermNode &node = *declNode->getChildNode(0);

    EmitVariableDeclarationConfig evdConfig;
    evdConfig.isDeclaration = true;
    evdConfig.isGlobalScope = mIndentLevel == 0;

    if (TIntermSymbol *symbolNode = node.getAsSymbolNode())
    {
        const TVariable &var = symbolNode->variable();
        if (mRewritePipelineVarOutput->IsInputVar(var.uniqueId()) ||
            mRewritePipelineVarOutput->IsOutputVar(var.uniqueId()))
        {
            // Some variables, like shader inputs/outputs/builtins, are declared in the WGSL source
            // outside of the traverser.
            return false;
        }
        emitVariableDeclaration({var.symbolType(), var.name(), var.getType()}, evdConfig);
    }
    else if (TIntermBinary *initNode = node.getAsBinaryNode())
    {
        ASSERT(initNode->getOp() == TOperator::EOpInitialize);
        TIntermSymbol *leftSymbolNode = initNode->getLeft()->getAsSymbolNode();
        TIntermTyped *valueNode       = initNode->getRight()->getAsTyped();
        ASSERT(leftSymbolNode && valueNode);

        const TVariable &var = leftSymbolNode->variable();
        if (mRewritePipelineVarOutput->IsInputVar(var.uniqueId()) ||
            mRewritePipelineVarOutput->IsOutputVar(var.uniqueId()))
        {
            // Some variables, like shader inputs/outputs/builtins, are declared in the WGSL source
            // outside of the traverser.
            return false;
        }

        if (valueNode->getAsAggregate() && valueNode->getAsAggregate()->getFunction())
        {
            const TFunction *func = valueNode->getAsAggregate()->getFunction();
            if (valueNode->getAsAggregate()->getOp() == EOpCallInternalRawFunction &&
                func->name() == "ANGLE_takePointer")
            {
                mIsActuallyOfPointerType.insert(leftSymbolNode->uniqueId());

                evdConfig.emitAsPointer =
                    GetWgslAddressSpaceForPointer(valueNode->getAsAggregate()->getChildNode(0));
            }
        }

        emitVariableDeclaration({var.symbolType(), var.name(), var.getType()}, evdConfig);
        mSink << " = ";
        groupedTraverse(*valueNode);
    }
    else
    {
        UNREACHABLE();
    }

    return false;
}

bool OutputWGSLTraverser::visitLoop(Visit, TIntermLoop *loopNode)
{
    const TLoopType loopType = loopNode->getType();

    switch (loopType)
    {
        case TLoopType::ELoopFor:
            return emitForLoop(loopNode);
        case TLoopType::ELoopWhile:
            return emitWhileLoop(loopNode);
        case TLoopType::ELoopDoWhile:
            return emulateDoWhileLoop(loopNode);
    }
}

bool OutputWGSLTraverser::emitForLoop(TIntermLoop *loopNode)
{
    ASSERT(loopNode->getType() == TLoopType::ELoopFor);

    TIntermNode *initNode  = loopNode->getInit();
    TIntermTyped *condNode = loopNode->getCondition();
    TIntermTyped *exprNode = loopNode->getExpression();

    mSink << "for (";

    if (initNode)
    {
        if (NeedsPhonyAssignment(*initNode))
        {
            mSink << "_ = ";
        }
        initNode->traverse(this);
    }
    else
    {
        mSink << " ";
    }

    mSink << "; ";

    if (condNode)
    {
        condNode->traverse(this);
    }

    mSink << "; ";

    if (exprNode)
    {
        if (NeedsPhonyAssignment(*exprNode))
        {
            mSink << "_ = ";
        }
        exprNode->traverse(this);
    }

    mSink << ")\n";

    loopNode->getBody()->traverse(this);

    return false;
}

bool OutputWGSLTraverser::emitWhileLoop(TIntermLoop *loopNode)
{
    ASSERT(loopNode->getType() == TLoopType::ELoopWhile);

    TIntermNode *initNode  = loopNode->getInit();
    TIntermTyped *condNode = loopNode->getCondition();
    TIntermTyped *exprNode = loopNode->getExpression();
    ASSERT(condNode);
    ASSERT(!initNode && !exprNode);

    emitIndentation();
    mSink << "while (";
    condNode->traverse(this);
    mSink << ")\n";
    loopNode->getBody()->traverse(this);

    return false;
}

bool OutputWGSLTraverser::emulateDoWhileLoop(TIntermLoop *loopNode)
{
    ASSERT(loopNode->getType() == TLoopType::ELoopDoWhile);

    // Emulate do-while with an infinite loop and a WGSL-special "continuing" and "break-if"
    // statement.
    //
    // Example GLSL:
    // do {
    //    // Loop body, which might contain 'continue'
    // } while(condition)
    //
    // Becomes WGSL:
    // loop {
    //   // Loop body, which might contain 'continue'

    //   continuing {
    //     break if !condition;
    //   }
    // }

    TIntermNode *initNode  = loopNode->getInit();
    TIntermTyped *condNode = loopNode->getCondition();
    TIntermTyped *exprNode = loopNode->getExpression();
    ASSERT(condNode);
    ASSERT(!initNode && !exprNode);

    emitIndentation();
    // Write an infinite loop.
    mSink << "loop {\n";
    mIndentLevel++;
    // The loop body may contain a "continue" branch.
    loopNode->getBody()->traverse(this);
    mSink << "\n";
    emitIndentation();
    // At the end of the loop, break if the loop condition dos not still hold.
    mSink << "continuing {\n";
    mIndentLevel++;
    emitIndentation();
    mSink << "break if !(";
    condNode->traverse(this);
    mSink << ");\n";
    mIndentLevel--;
    emitIndentation();
    mSink << "}\n";
    mIndentLevel--;
    emitIndentation();
    mSink << "}";

    return false;
}

bool OutputWGSLTraverser::visitBranch(Visit, TIntermBranch *branchNode)
{
    const TOperator flowOp = branchNode->getFlowOp();
    TIntermTyped *exprNode = branchNode->getExpression();

    emitIndentation();

    switch (flowOp)
    {
        case TOperator::EOpKill:
        {
            ASSERT(exprNode == nullptr);
            mSink << "discard";
        }
        break;

        case TOperator::EOpReturn:
        {
            mSink << "return";
            if (exprNode)
            {
                mSink << " ";
                exprNode->traverse(this);
            }
        }
        break;

        case TOperator::EOpBreak:
        {
            ASSERT(exprNode == nullptr);
            mSink << "break";
        }
        break;

        case TOperator::EOpContinue:
        {
            ASSERT(exprNode == nullptr);
            mSink << "continue";
        }
        break;

        default:
        {
            UNREACHABLE();
        }
    }

    return false;
}

void OutputWGSLTraverser::visitPreprocessorDirective(TIntermPreprocessorDirective *node)
{
    // No preprocessor directives expected at this point.
    UNREACHABLE();
}

void OutputWGSLTraverser::emitBareTypeName(const TType &type)
{
    WriteWgslBareTypeName(mSink, type, {});
}

void OutputWGSLTraverser::emitType(const TType &type)
{
    WriteWgslType(mSink, type, {});
}

// Unlike Vulkan having auto viewport flipping extension, in WGPU we have to flip gl_Position.y
// manually.
// This operation performs flipping the gl_Position.y using this expression:
// gl_Position.y = gl_Position.y * negViewportScaleY
[[nodiscard]] bool AppendVertexShaderPositionYCorrectionToMain(TCompiler *compiler,
                                                               TIntermBlock *root,
                                                               TSymbolTable *symbolTable,
                                                               TIntermTyped *negFlipY)
{
    // Create a symbol reference to "gl_Position"
    const TVariable *position  = BuiltInVariable::gl_Position();
    TIntermSymbol *positionRef = new TIntermSymbol(position);

    // Create a swizzle to "gl_Position.y"
    TVector<uint32_t> swizzleOffsetY;
    swizzleOffsetY.push_back(1);
    TIntermSwizzle *positionY = new TIntermSwizzle(positionRef, swizzleOffsetY);

    // Create the expression "gl_Position.y * negFlipY"
    TIntermBinary *inverseY = new TIntermBinary(EOpMul, positionY->deepCopy(), negFlipY);

    // Create the assignment "gl_Position.y = gl_Position.y * negViewportScaleY
    TIntermTyped *positionYLHS = positionY->deepCopy();
    TIntermBinary *assignment  = new TIntermBinary(TOperator::EOpAssign, positionYLHS, inverseY);

    // Append the assignment as a statement at the end of the shader.
    return RunAtTheEndOfShader(compiler, root, assignment, symbolTable);
}

// This operation performs the viewport depth translation needed by WGPU. GL uses a
// clip space z range of -1 to +1 where as WGPU uses 0 to 1. The translation becomes
// this expression
//
//     z_wgpu = 0.5 * (w_gl + z_gl)
//
// where z_wgpu is the depth output of a WGPU vertex shader and z_gl is the same for GL.
bool AppendVertexShaderDepthCorrectionToMain(TCompiler *compiler,
                                             TIntermBlock *root,
                                             const DriverUniform *driverUniforms)
{
    const TVariable *position  = BuiltInVariable::gl_Position();
    TIntermSymbol *positionRef = new TIntermSymbol(position);

    TVector<uint32_t> swizzleOffsetZ = {2};
    TIntermSwizzle *positionZ        = new TIntermSwizzle(positionRef, swizzleOffsetZ);

    TIntermConstantUnion *oneHalf = CreateFloatNode(0.5f, EbpMedium);

    TVector<uint32_t> swizzleOffsetW = {3};
    TIntermSwizzle *positionW        = new TIntermSwizzle(positionRef->deepCopy(), swizzleOffsetW);

    // Create the expression "(gl_Position.z + gl_Position.w) * 0.5".
    TIntermBinary *zPlusW = new TIntermBinary(EOpAdd, positionZ->deepCopy(), positionW->deepCopy());
    TIntermBinary *halfZPlusW = new TIntermBinary(EOpMul, zPlusW, oneHalf->deepCopy());

    // Create the assignment "gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5"
    TIntermTyped *positionZLHS = positionZ->deepCopy();
    TIntermBinary *assignment  = new TIntermBinary(TOperator::EOpAssign, positionZLHS, halfZPlusW);

    // Apply depth correction if needed
    TIntermBlock *block = new TIntermBlock;
    block->appendStatement(assignment);
    TIntermIfElse *ifCall = new TIntermIfElse(driverUniforms->getTransformDepth(), block, nullptr);

    // Append the assignment as a statement at the end of the shader.
    return RunAtTheEndOfShader(compiler, root, ifCall, &compiler->getSymbolTable());
}

// WebGPU's @builtin(position) is in framebuffer coordinates, with the origin at the upper left
// corner, and the backend renders the default framebuffer upside down relative to GL so that its
// origin is at the lower left corner. This operation flips gl_FragCoord.y for flipped framebuffers.
// It replaces gl_FragCoord with a variable that is set at the start of main():
//
//     ANGLE_flippedFragCoord = vec4((gl_FragCoord.xy - pivot) * flipXY + pivot, gl_FragCoord.zw)
//
// where pivot is half the render area and flipXY is the driver uniforms' fragment flip.
[[nodiscard]] bool InsertFragCoordCorrection(TCompiler *compiler,
                                             TIntermBlock *root,
                                             const DriverUniform *driverUniforms)
{
    TSymbolTable *symbolTable  = &compiler->getSymbolTable();
    const TVariable *fragCoord = static_cast<const TVariable *>(
        symbolTable->findBuiltIn(ImmutableString("gl_FragCoord"), compiler->getShaderVersion()));

    TVariable *flippedFragCoord =
        new TVariable(symbolTable, ImmutableString("ANGLE_flippedFragCoord"),
                      StaticType::GetBasic<EbtFloat, EbpHigh, 4>(), SymbolType::AngleInternal);
    DeclareGlobalVariable(root, flippedFragCoord);
    if (!ReplaceVariable(compiler, root, fragCoord, flippedFragCoord))
    {
        return false;
    }

    TIntermTyped *flipXY = driverUniforms->getFlipXY(symbolTable, DriverUniformFlip::Fragment);
    TIntermTyped *pivot  = driverUniforms->getHalfRenderArea();

    TIntermSwizzle *fragCoordXY = new TIntermSwizzle(new TIntermSymbol(fragCoord), {0, 1});
    TIntermSwizzle *fragCoordZW = new TIntermSwizzle(new TIntermSymbol(fragCoord), {2, 3});

    // Create the expression "(gl_FragCoord.xy - pivot) * flipXY + pivot"
    TIntermBinary *removePivot = new TIntermBinary(EOpSub, fragCoordXY, pivot);
    TIntermBinary *flippedXY   = new TIntermBinary(EOpMul, removePivot, flipXY);
    TIntermBinary *plusPivot   = new TIntermBinary(EOpAdd, flippedXY, pivot->deepCopy());

    TIntermSequence args = {plusPivot, fragCoordZW};
    TIntermTyped *flippedValue =
        TIntermAggregate::CreateConstructor(*StaticType::GetBasic<EbtFloat, EbpHigh, 4>(), &args);
    TIntermBinary *assignment =
        new TIntermBinary(EOpAssign, new TIntermSymbol(flippedFragCoord), flippedValue);

    TIntermSequence *mainSequence = FindMain(root)->getBody()->getSequence();
    mainSequence->insert(mainSequence->begin(), assignment);

    return compiler->validateAST(root);
}

// dFdx() and dFdy() are the derivatives in the window coordinates of GL (OpenGL ES 3.0 section
// 3.9.2, GLSL ES 3.00 section 8.9), whose origin is at the lower left corner, and dpdx() and dpdy()
// of WGSL are the derivatives in the framebuffer coordinates of WebGPU, which the backend flips
// like gl_FragCoord (see InsertFragCoordCorrection()). This operation multiplies the derivatives by
// the driver uniforms' fragment flip:
//
//     dFdx(p) * flipXY.x
//     dFdy(p) * flipXY.y
//
// fwidth(p), abs(dFdx(p)) + abs(dFdy(p)), is the same in both coordinates.
[[nodiscard]] bool InsertDerivativesCorrection(TCompiler *compiler,
                                               TIntermBlock *root,
                                               const DriverUniform *driverUniforms)
{
    class Traverser : public TIntermTraverser
    {
      public:
        Traverser(TSymbolTable *symbolTable, const DriverUniform *driverUniforms)
            : TIntermTraverser(true, false, false, symbolTable), mDriverUniforms(driverUniforms)
        {}

        bool visitUnary(Visit visit, TIntermUnary *node) override
        {
            correct(node, node->getOp());
            return true;
        }

        bool visitAggregate(Visit visit, TIntermAggregate *node) override
        {
            correct(node, node->getOp());
            return true;
        }

      private:
        void correct(TIntermTyped *node, TOperator op)
        {
            if (op != EOpDFdx && op != EOpDFdy)
            {
                return;
            }
            TIntermTyped *flipXY =
                mDriverUniforms->getFlipXY(mSymbolTable, DriverUniformFlip::Fragment);
            TIntermTyped *flip =
                (new TIntermSwizzle(flipXY, {op == EOpDFdx ? 0u : 1u}))->fold(nullptr);
            queueReplacement(
                new TIntermBinary(node->isVector() ? EOpVectorTimesScalar : EOpMul, node, flip),
                OriginalNode::BECOMES_CHILD);
        }

        const DriverUniform *mDriverUniforms;
    };

    Traverser traverser(&compiler->getSymbolTable(), driverUniforms);
    root->traverse(&traverser);
    return traverser.updateTree(compiler, root);
}

// The fragment shader built-ins of OES_sample_variables that the shader uses.
struct SampleVariablesUsage
{
    bool sampleID       = false;
    bool samplePosition = false;
    bool sampleMaskIn   = false;
    bool sampleMask     = false;
    bool numSamples     = false;
};

SampleVariablesUsage FindSampleVariablesUsage(const TCompiler &compiler)
{
    SampleVariablesUsage usage;
    for (const ShaderVariable &inputVarying : compiler.getInputVaryings())
    {
        if (inputVarying.isBuiltIn())
        {
            usage.sampleID       = usage.sampleID || inputVarying.name == "gl_SampleID";
            usage.samplePosition = usage.samplePosition || inputVarying.name == "gl_SamplePosition";
            usage.sampleMaskIn   = usage.sampleMaskIn || inputVarying.name == "gl_SampleMaskIn";
        }
    }
    for (const ShaderVariable &outputVariable : compiler.getOutputVariables())
    {
        usage.sampleMask = usage.sampleMask ||
                           (outputVariable.isBuiltIn() && outputVariable.name == "gl_SampleMask");
    }
    for (const ShaderVariable &uniform : compiler.getUniforms())
    {
        usage.numSamples =
            usage.numSamples || (uniform.isBuiltIn() && uniform.name == "gl_NumSamples");
    }
    return usage;
}

// WGSL has no built-in for gl_SamplePosition (OES_sample_variables), the position of the sample
// within the pixel. This operation replaces gl_SamplePosition with a variable that is computed from
// gl_SampleID at the start of main():
//
//     ANGLE_samplePosition = vec2(0.5, 0.5);
//     if (numSamples > 1u)
//     {
//         ANGLE_samplePosition = vec2(vec4(0.375, 0.875, 0.125, 0.625)[gl_SampleID],
//                                     vec4(0.125, 0.375, 0.625, 0.875)[gl_SampleID]);
//     }
//     ANGLE_samplePosition = (ANGLE_samplePosition - 0.5) * flipXY + 0.5;
//
// The positions are the standard sample locations of WebGPU, whose only multisampled sample count
// is 4, in framebuffer coordinates: the origin is at the upper left corner of the pixel. They are
// flipped like gl_FragCoord (see InsertFragCoordCorrection()), around the center of the pixel, so
// that they are in the pixel space of GL. The use of gl_SampleID makes the shader run per sample,
// as the extension requires.
[[nodiscard]] bool InsertSamplePosition(TCompiler *compiler,
                                        TIntermBlock *root,
                                        const DriverUniform *driverUniforms)
{
    TSymbolTable *symbolTable       = &compiler->getSymbolTable();
    const TVariable *samplePosition = static_cast<const TVariable *>(symbolTable->findBuiltIn(
        ImmutableString("gl_SamplePosition"), compiler->getShaderVersion()));
    const TVariable *sampleID       = static_cast<const TVariable *>(
        symbolTable->findBuiltIn(ImmutableString("gl_SampleID"), compiler->getShaderVersion()));
    ASSERT(samplePosition && sampleID);

    const TType *vec2Type          = StaticType::GetBasic<EbtFloat, EbpHigh, 2>();
    TVariable *angleSamplePosition = new TVariable(
        symbolTable, ImmutableString("ANGLE_samplePosition"), vec2Type, SymbolType::AngleInternal);
    DeclareGlobalVariable(root, angleSamplePosition);
    if (!ReplaceVariable(compiler, root, samplePosition, angleSamplePosition))
    {
        return false;
    }

    TIntermBlock *block = new TIntermBlock;

    // ANGLE_samplePosition = vec2(0.5, 0.5);
    constexpr float kPixelCenter[2] = {0.5f, 0.5f};
    block->appendStatement(new TIntermBinary(EOpAssign, new TIntermSymbol(angleSamplePosition),
                                             CreateVecNode(kPixelCenter, EbpHigh)));

    // if (numSamples > 1u) { ANGLE_samplePosition = vec2(...[gl_SampleID], ...[gl_SampleID]); }
    constexpr float kSamplePositions4X[4] = {0.375f, 0.875f, 0.125f, 0.625f};
    constexpr float kSamplePositions4Y[4] = {0.125f, 0.375f, 0.625f, 0.875f};
    TIntermTyped *positionX =
        new TIntermBinary(EOpIndexIndirect, CreateVecNode(kSamplePositions4X, EbpHigh),
                          new TIntermSymbol(sampleID));
    TIntermTyped *positionY =
        new TIntermBinary(EOpIndexIndirect, CreateVecNode(kSamplePositions4Y, EbpHigh),
                          new TIntermSymbol(sampleID));
    TIntermSequence positionArgs    = {positionX, positionY};
    TIntermBlock *multisampledBlock = new TIntermBlock;
    multisampledBlock->appendStatement(
        new TIntermBinary(EOpAssign, new TIntermSymbol(angleSamplePosition),
                          TIntermAggregate::CreateConstructor(*vec2Type, &positionArgs)));
    TIntermBinary *isMultisampled =
        new TIntermBinary(EOpGreaterThan, driverUniforms->getNumSamples(), CreateUIntNode(1));
    block->appendStatement(new TIntermIfElse(isMultisampled, multisampledBlock, nullptr));

    // ANGLE_samplePosition = (ANGLE_samplePosition - 0.5) * flipXY + 0.5;
    TIntermTyped *flipXY = driverUniforms->getFlipXY(symbolTable, DriverUniformFlip::Fragment);
    TIntermBinary *removePivot = new TIntermBinary(EOpSub, new TIntermSymbol(angleSamplePosition),
                                                   CreateFloatNode(0.5f, EbpHigh));
    TIntermBinary *flipped     = new TIntermBinary(EOpMul, removePivot, flipXY);
    TIntermBinary *plusPivot   = new TIntermBinary(EOpAdd, flipped, CreateFloatNode(0.5f, EbpHigh));
    block->appendStatement(
        new TIntermBinary(EOpAssign, new TIntermSymbol(angleSamplePosition), plusPivot));

    TIntermSequence *mainSequence = FindMain(root)->getBody()->getSequence();
    mainSequence->insert(mainSequence->begin(), block);

    return compiler->validateAST(root);
}

// gl_SampleMaskIn (OES_sample_variables) is the coverage of the fragment, without the samples that
// GL_SAMPLE_COVERAGE excludes (OpenGL ES 3.0 section 4.1.3), and only the bit of the current sample
// when the shader runs per sample. The sample_mask input of WGSL is the coverage of the primitive,
// as WebGPU applies the sample mask of the pipeline after the fragment shader. This operation
// replaces gl_SampleMaskIn with a variable that is set at the start of main():
//
//     ANGLE_sampleMaskIn[0] = int(uint(gl_SampleMaskIn[0]) & sampleCoverageMask);
//
// or, when the shader uses gl_SampleID or gl_SamplePosition, which make it run per sample:
//
//     ANGLE_sampleMaskIn[0] =
//         int(uint(gl_SampleMaskIn[0]) & sampleCoverageMask & (1u << uint(gl_SampleID)));
//
// where sampleCoverageMask is the mask in the driver uniforms of the samples that sample coverage
// leaves covered, all of them for single-sampled framebuffers.
[[nodiscard]] bool InsertSampleMaskInCorrection(TCompiler *compiler,
                                                TIntermBlock *root,
                                                const DriverUniform *driverUniforms,
                                                bool perSampleShading)
{
    TSymbolTable *symbolTable     = &compiler->getSymbolTable();
    const TVariable *sampleMaskIn = static_cast<const TVariable *>(
        symbolTable->findBuiltIn(ImmutableString("gl_SampleMaskIn"), compiler->getShaderVersion()));
    ASSERT(sampleMaskIn);
    ASSERT(sampleMaskIn->getType().getOutermostArraySize() == 1);

    TType *sampleMaskInType = new TType(sampleMaskIn->getType());
    sampleMaskInType->setQualifier(EvqGlobal);
    TVariable *angleSampleMaskIn = new TVariable(symbolTable, ImmutableString("ANGLE_sampleMaskIn"),
                                                 sampleMaskInType, SymbolType::AngleInternal);
    DeclareGlobalVariable(root, angleSampleMaskIn);
    if (!ReplaceVariable(compiler, root, sampleMaskIn, angleSampleMaskIn))
    {
        return false;
    }

    const TType *uintType            = StaticType::GetBasic<EbtUInt, EbpHigh>();
    TIntermSequence sampleMaskInArgs = {
        new TIntermBinary(EOpIndexDirect, new TIntermSymbol(sampleMaskIn), CreateIndexNode(0))};
    TIntermTyped *mask = TIntermAggregate::CreateConstructor(*uintType, &sampleMaskInArgs);
    mask = new TIntermBinary(EOpBitwiseAnd, mask, driverUniforms->getSampleCoverageMask());

    if (perSampleShading)
    {
        const TVariable *sampleID = static_cast<const TVariable *>(
            symbolTable->findBuiltIn(ImmutableString("gl_SampleID"), compiler->getShaderVersion()));
        ASSERT(sampleID);
        TIntermSequence sampleIDArgs = {new TIntermSymbol(sampleID)};
        TIntermTyped *sampleBit =
            new TIntermBinary(EOpBitShiftLeft, CreateUIntNode(1),
                              TIntermAggregate::CreateConstructor(*uintType, &sampleIDArgs));
        mask = new TIntermBinary(EOpBitwiseAnd, mask, sampleBit);
    }

    TIntermSequence maskArgs  = {mask};
    TIntermBinary *assignment = new TIntermBinary(
        EOpAssign,
        new TIntermBinary(EOpIndexDirect, new TIntermSymbol(angleSampleMaskIn), CreateIndexNode(0)),
        TIntermAggregate::CreateConstructor(*StaticType::GetBasic<EbtInt, EbpHigh>(), &maskArgs));

    TIntermSequence *mainSequence = FindMain(root)->getBody()->getSequence();
    mainSequence->insert(mainSequence->begin(), assignment);

    return compiler->validateAST(root);
}

// Returns the fragment shader output that is linked to color number zero: the output with location
// 0, or the only output if it has no location. Returns nullptr if there is none.
const TVariable *FindColorZeroOutput(TIntermBlock *root)
{
    const TVariable *outputWithoutLocation = nullptr;
    size_t outputCount                     = 0;
    for (TIntermNode *node : *root->getSequence())
    {
        TIntermDeclaration *declaration = node->getAsDeclarationNode();
        if (declaration == nullptr)
        {
            continue;
        }
        for (TIntermNode *declarator : *declaration->getSequence())
        {
            TIntermSymbol *symbol = declarator->getAsSymbolNode();
            if (symbol == nullptr || symbol->getType().getQualifier() != EvqFragmentOut)
            {
                continue;
            }
            ++outputCount;
            const int location = symbol->getType().getLayoutQualifier().location;
            if (location == 0)
            {
                return &symbol->variable();
            }
            if (location == -1)
            {
                outputWithoutLocation = &symbol->variable();
            }
        }
    }
    return outputCount == 1 ? outputWithoutLocation : nullptr;
}

// WebGPU rejects the render pipelines that enable alpha to coverage if their fragment shader writes
// sample_mask, so the backend doesn't enable it in the pipelines of the shaders that write
// gl_SampleMask, and they emulate it. The OpenGL ES 3.0 specification, section 4.1.3, ANDs the
// coverage with a coverage generated from the alpha of the output linked to color number zero, and
// OES_sample_variables ANDs it with gl_SampleMask, so this operation ANDs gl_SampleMask with the
// coverage of the alpha at the end of main():
//
//     if (alphaToCoverage)
//     {
//         gl_SampleMask[0] &= int((0xFB910u >> (uint(clamp(color.a, 0.0, 1.0) * 4.0 + 0.5) << 2u))
//                                 & 0xFu);
//     }
//
// where alphaToCoverage is set in the driver uniforms when alpha to coverage is enabled and the
// framebuffer is multisampled, which in WebGPU means 4 samples. The alpha covers round(alpha * 4)
// of the samples, which are the samples that the Metal backend chooses when it emulates alpha to
// coverage: 0000, 0001, 1001, 1011 and 1111. Section 4.1.3 skips alpha to coverage when the draw
// buffer of color number zero has an integer format, whose output is an integer, so the operation
// does nothing when the output isn't a float vec4. The alpha is undefined when the shader doesn't
// write the output.
[[nodiscard]] bool InsertAlphaToCoverageEmulation(TCompiler *compiler,
                                                  TIntermBlock *root,
                                                  const DriverUniform *driverUniforms)
{
    const TVariable *color = FindColorZeroOutput(root);
    if (color == nullptr || color->getType().getBasicType() != EbtFloat ||
        color->getType().getNominalSize() != 4)
    {
        return true;
    }
    const TIntermSymbol *sampleMaskSymbol = FindSymbolNode(root, ImmutableString("gl_SampleMask"));
    ASSERT(sampleMaskSymbol);

    TSymbolTable *symbolTable = &compiler->getSymbolTable();
    const int shaderVersion   = compiler->getShaderVersion();

    TIntermTyped *colorZero = new TIntermSymbol(color);
    if (color->getType().isArray())
    {
        colorZero = new TIntermBinary(EOpIndexDirect, colorZero, CreateIndexNode(0));
    }
    TIntermTyped *alpha        = new TIntermSwizzle(colorZero, {3});
    TIntermTyped *clampedAlpha = CreateBuiltInFunctionCallNode(
        "clamp", {alpha, CreateFloatNode(0.0f, EbpHigh), CreateFloatNode(1.0f, EbpHigh)},
        *symbolTable, shaderVersion);
    TIntermTyped *scaledAlpha = new TIntermBinary(
        EOpAdd, new TIntermBinary(EOpMul, clampedAlpha, CreateFloatNode(4.0f, EbpHigh)),
        CreateFloatNode(0.5f, EbpHigh));
    TIntermSequence coveredSamplesArgs = {scaledAlpha};
    TIntermTyped *coveredSamples       = TIntermAggregate::CreateConstructor(
        *StaticType::GetBasic<EbtUInt, EbpHigh>(), &coveredSamplesArgs);
    TIntermTyped *alphaMask =
        new TIntermBinary(EOpBitShiftRight, CreateUIntNode(0xFB910u),
                          new TIntermBinary(EOpBitShiftLeft, coveredSamples, CreateUIntNode(2)));
    alphaMask = new TIntermBinary(EOpBitwiseAnd, alphaMask, CreateUIntNode(0xFu));
    TIntermSequence alphaMaskArgs = {alphaMask};

    TIntermBlock *alphaToCoverageBlock = new TIntermBlock;
    alphaToCoverageBlock->appendStatement(new TIntermBinary(
        EOpBitwiseAndAssign,
        new TIntermBinary(EOpIndexDirect, new TIntermSymbol(&sampleMaskSymbol->variable()),
                          CreateIndexNode(0)),
        TIntermAggregate::CreateConstructor(*StaticType::GetBasic<EbtInt, EbpHigh>(),
                                            &alphaMaskArgs)));

    return RunAtTheEndOfShader(
        compiler, root,
        new TIntermIfElse(driverUniforms->getAlphaToCoverage(), alphaToCoverageBlock, nullptr),
        symbolTable);
}

// Implements the built-ins of OES_sample_variables that WGSL has no direct equivalent of.
// gl_SampleID is the sample_index input and gl_SampleMaskIn and gl_SampleMask are the sample_mask
// input and output (see RewritePipelineVariables.cpp).
[[nodiscard]] bool RewriteSampleVariables(TCompiler *compiler,
                                          TIntermBlock *root,
                                          const DriverUniform *driverUniforms)
{
    const SampleVariablesUsage usage = FindSampleVariablesUsage(*compiler);

    // gl_NumSamples is the sample count of the draw framebuffer, 1 if it is single-sampled.
    if (usage.numSamples)
    {
        const TVariable *numSamples =
            static_cast<const TVariable *>(compiler->getSymbolTable().findBuiltIn(
                ImmutableString("gl_NumSamples"), compiler->getShaderVersion()));
        ASSERT(numSamples);
        TIntermSequence args = {driverUniforms->getNumSamples()};
        TIntermTyped *numSamplesInt =
            TIntermAggregate::CreateConstructor(*StaticType::GetBasic<EbtInt, EbpLow>(), &args);
        if (!ReplaceVariableWithTyped(compiler, root, numSamples, numSamplesInt))
        {
            return false;
        }
    }

    if (usage.sampleMaskIn && !InsertSampleMaskInCorrection(compiler, root, driverUniforms,
                                                            usage.sampleID || usage.samplePosition))
    {
        return false;
    }

    if (usage.samplePosition && !InsertSamplePosition(compiler, root, driverUniforms))
    {
        return false;
    }

    // The OpenGL ES 3.0 specification, section 4.1.3, changes the coverage only if the framebuffer
    // is multisampled, but WebGPU discards the fragments of single-sampled framebuffers whose
    // sample_mask output has bit 0 unset, so write all of the bits of gl_SampleMask for them.
    if (usage.sampleMask && !RewriteSampleMask(compiler, root, &compiler->getSymbolTable(),
                                               driverUniforms->getNumSamples()))
    {
        return false;
    }

    if (usage.sampleMask && !InsertAlphaToCoverageEmulation(compiler, root, driverUniforms))
    {
        return false;
    }

    return true;
}

// GLSL modf(x, out i) returns the fractional part of x and sets i to its whole part, both of the
// sign of x (GLSL ES 3.00 section 8.3). The modf() of WGSL returns a struct of both parts instead.
// This operation replaces the calls of modf() with calls of functions that are added to the shader,
// one for each type:
//
//     genType f(genType x, out genType i)
//     {
//         i = trunc(x);
//         return x - i;
//     }
//
// which are the parts that WGSL defines modf() to return. Then the out arguments are passed like
// those of the other functions, which PullExpressionsIntoFunctions() makes translatable.
class RewriteModfTraverser : public TIntermTraverser
{
  public:
    RewriteModfTraverser(TSymbolTable *symbolTable, int shaderVersion)
        : TIntermTraverser(true, false, false, symbolTable), mShaderVersion(shaderVersion)
    {}

    bool visitAggregate(Visit visit, TIntermAggregate *node) override
    {
        if (node->getOp() != EOpModf)
        {
            return true;
        }
        ASSERT(node->getChildCount() == 2);
        TIntermSequence args = {node->getChildNode(0), node->getChildNode(1)};
        queueReplacement(TIntermAggregate::CreateFunctionCall(*getFunction(node->getType()), &args),
                         OriginalNode::IS_DROPPED);
        mFound = true;
        // The arguments are traversed in the next iteration, after the replacement.
        return false;
    }

    void nextIteration() { mFound = false; }
    bool found() const { return mFound; }

    // Returns the definitions of the functions that the last iteration added.
    TIntermSequence takeNewFunctionDefinitions()
    {
        TIntermSequence definitions;
        definitions.swap(mFunctionDefinitions);
        return definitions;
    }

  private:
    const TFunction *getFunction(const TType &type)
    {
        for (const auto &[functionType, function] : mFunctions)
        {
            if (functionType == type)
            {
                return function;
            }
        }

        TType *returnType = new TType(type);
        returnType->setQualifier(EvqTemporary);
        TFunction *function = new TFunction(mSymbolTable, kEmptyImmutableString,
                                            SymbolType::AngleInternal, returnType, false);

        TType *xType = new TType(type);
        xType->setQualifier(EvqParamIn);
        TVariable *x =
            new TVariable(mSymbolTable, kEmptyImmutableString, xType, SymbolType::AngleInternal);
        function->addParameter(x);

        TType *iType = new TType(type);
        iType->setQualifier(EvqParamOut);
        TVariable *i =
            new TVariable(mSymbolTable, kEmptyImmutableString, iType, SymbolType::AngleInternal);
        function->addParameter(i);

        TIntermBlock *body = new TIntermBlock;
        body->appendStatement(
            new TIntermBinary(EOpAssign, new TIntermSymbol(i),
                              CreateBuiltInFunctionCallNode("trunc", {new TIntermSymbol(x)},
                                                            *mSymbolTable, mShaderVersion)));
        body->appendStatement(new TIntermBranch(
            EOpReturn, new TIntermBinary(EOpSub, new TIntermSymbol(x), new TIntermSymbol(i))));

        mFunctionDefinitions.push_back(
            new TIntermFunctionDefinition(new TIntermFunctionPrototype(function), body));
        mFunctions.emplace_back(type, function);
        return function;
    }

    const int mShaderVersion;
    bool mFound = false;
    TVector<std::pair<TType, const TFunction *>> mFunctions;
    TIntermSequence mFunctionDefinitions;
};

[[nodiscard]] bool RewriteModf(TCompiler *compiler, TIntermBlock *root)
{
    RewriteModfTraverser traverser(&compiler->getSymbolTable(), compiler->getShaderVersion());
    do
    {
        traverser.nextIteration();
        root->traverse(&traverser);
        // The functions are defined before the calls that replace the calls of modf().
        root->insertChildNodes(0, traverser.takeNewFunctionDefinitions());
        if (!traverser.updateTree(compiler, root))
        {
            return false;
        }
    } while (traverser.found());
    return true;
}

// Returns whether the expression |node| contains a constant that is an infinity or a NaN.
bool HasNonFiniteConstant(TIntermNode *node)
{
    class Finder : public TIntermTraverser
    {
      public:
        Finder() : TIntermTraverser(true, false, false) {}

        void visitConstantUnion(TIntermConstantUnion *node) override
        {
            const TConstantUnion *values = node->getConstantValue();
            for (size_t i = 0; i < node->getType().getObjectSize(); ++i)
            {
                const TConstantUnion &value = ANGLE_UNSAFE_TODO(values[i]);
                if (value.getType() == EbtFloat && !std::isfinite(value.getFConst()))
                {
                    mFound = true;
                }
            }
        }

        bool mFound = false;
    };
    Finder finder;
    node->traverse(&finder);
    return finder.mFound;
}

// GLSL constants can be infinities and NaNs: the floating point literals that are too large are
// infinities (GLSL ES 3.00 section 4.1.4), and constant folding generates them as IEEE 754 does
// (section 4.5.1). WGSL can't express them as const-expressions, so the translator emits them as
// runtime expressions (see WGSLProgramPrelude::nonFiniteFloat()). This operation makes the
// declarations whose initializers contain them translatable: the constants become variables, as
// the initializers of WGSL constants must be const-expressions, and the initializers of the global
// variables are assigned at the start of main(), as the initializers of WGSL module-scope variables
// must be const-expressions too.
[[nodiscard]] bool RewriteNonFiniteConstantDeclarations(TCompiler *compiler, TIntermBlock *root)
{
    // Find the constants whose initializers contain infinities or NaNs.
    class ConstantFinder : public TIntermTraverser
    {
      public:
        ConstantFinder() : TIntermTraverser(true, false, false) {}

        bool visitDeclaration(Visit visit, TIntermDeclaration *node) override
        {
            ASSERT(node->getChildCount() == 1);
            TIntermBinary *initNode = node->getChildNode(0)->getAsBinaryNode();
            if (initNode && initNode->getLeft()->getQualifier() == EvqConst &&
                HasNonFiniteConstant(initNode->getRight()))
            {
                mConstants.push_back(&initNode->getLeft()->getAsSymbolNode()->variable());
            }
            return false;
        }

        TVector<const TVariable *> mConstants;
    };
    ConstantFinder finder;
    root->traverse(&finder);

    // Replace the constants with variables, global or local like the constants.
    TIntermSequence &globals = *root->getSequence();
    for (const TVariable *constant : finder.mConstants)
    {
        const bool isGlobal =
            std::any_of(globals.begin(), globals.end(), [constant](TIntermNode *node) {
                TIntermDeclaration *declaration = node->getAsDeclarationNode();
                return declaration && &ViewDeclaration(*declaration).symbol.variable() == constant;
            });
        TType *type = new TType(constant->getType());
        type->setQualifier(isGlobal ? EvqGlobal : EvqTemporary);
        if (!ReplaceVariable(compiler, root, constant,
                             new TVariable(&compiler->getSymbolTable(), constant->name(), type,
                                           constant->symbolType())))
        {
            return false;
        }
    }

    // Assign the global variables whose initializers contain infinities or NaNs at the start of
    // main().
    TIntermSequence initializers;
    for (TIntermNode *node : globals)
    {
        TIntermDeclaration *declaration = node->getAsDeclarationNode();
        if (!declaration)
        {
            continue;
        }
        ASSERT(declaration->getChildCount() == 1);
        TIntermBinary *initNode = declaration->getChildNode(0)->getAsBinaryNode();
        if (!initNode || !HasNonFiniteConstant(initNode->getRight()))
        {
            continue;
        }
        TIntermSymbol *symbol = initNode->getLeft()->getAsSymbolNode();
        declaration->replaceChildNode(initNode, symbol);
        initializers.push_back(
            new TIntermBinary(EOpAssign, symbol->deepCopy(), initNode->getRight()));
    }
    TIntermSequence *mainSequence = FindMain(root)->getBody()->getSequence();
    mainSequence->insert(mainSequence->begin(), initializers.begin(), initializers.end());

    return compiler->validateAST(root);
}

}  // namespace

TranslatorWGSL::TranslatorWGSL(sh::GLenum type, ShShaderSpec spec, ShShaderOutput output)
    : TCompiler(type, spec, output)
{}

bool TranslatorWGSL::preTranslateTreeModifications(TIntermBlock *root,
                                                   const ShCompileOptions &compileOptions,
                                                   const TVariable **defaultUniformBlockOut)
{
    if (!RewriteNonFiniteConstantDeclarations(this, root))
    {
        return false;
    }

    // WGSL has no row-major matrices. A row-major matrix of C columns and R rows has the layout of
    // a column-major matrix of R columns and C rows, so the uniform blocks have the transposed
    // matrices, which the expressions that read them transpose. Only ESSL 3.00 and later have
    // uniform blocks.
    if (getShaderVersion() >= 300 && !RewriteRowMajorMatrices(this, root, &getSymbolTable()))
    {
        return false;
    }

    if (!RewriteModf(this, root))
    {
        return false;
    }

    if (!PullExpressionsIntoFunctions(this, root))
    {
        return false;
    }

    if (!EmulateMutableFunctionParams(this, root))
    {
        return false;
    }

    if (!RewriteMixedTypeMathExprs(this, root))
    {
        return false;
    }

    if (!RewriteMultielementSwizzleAssignment(this, root))
    {
        return false;
    }

    int aggregateTypesUsedForUniforms = 0;
    for (const auto &uniform : getUniforms())
    {
        if (uniform.isStruct() || uniform.isArrayOfArrays())
        {
            ++aggregateTypesUsedForUniforms;
        }
    }

    // TODO(anglebug.com/42267100): just use the struct mode to avoid a rewrite of the interface
    // block by ReduceInterfaceBlocks into a struct.
    DriverUniform driverUniforms(DriverUniformMode::InterfaceBlock, SH_WGSL_OUTPUT);
    ASSERT(getShaderType() != GL_COMPUTE_SHADER);
    if (compileOptions.useIR)
    {
        driverUniforms.findDeclarationAddedByIR(root);
    }
    else
    {
        driverUniforms.addGraphicsDriverUniformsToShader(root, &getSymbolTable());
    }

    if (getShaderType() == GL_VERTEX_SHADER)
    {
        TIntermTyped *flipNegY =
            driverUniforms.getFlipXY(&getSymbolTable(), DriverUniformFlip::PreFragment);
        flipNegY = (new TIntermSwizzle(flipNegY, {1}))->fold(nullptr);

        if (!AppendVertexShaderPositionYCorrectionToMain(this, root, &getSymbolTable(), flipNegY))
        {
            return false;
        }

        if (!AppendVertexShaderDepthCorrectionToMain(this, root, &driverUniforms))
        {
            return false;
        }
    }

    if (getShaderType() == GL_FRAGMENT_SHADER &&
        FindSymbolNode(root, BuiltInVariable::gl_FragCoord()->name()) != nullptr)
    {
        if (!InsertFragCoordCorrection(this, root, &driverUniforms))
        {
            return false;
        }
    }

    if (getShaderType() == GL_FRAGMENT_SHADER &&
        !InsertDerivativesCorrection(this, root, &driverUniforms))
    {
        return false;
    }

    if (getShaderType() == GL_FRAGMENT_SHADER &&
        !RewriteSampleVariables(this, root, &driverUniforms))
    {
        return false;
    }

    // Samplers are legal as function parameters, but samplers within structs or arrays are not
    // allowed in WGSL
    // (https://www.w3.org/TR/WGSL/#function-call-expr:~:text=A%20function%20parameter,a%20sampler%20type).
    // TODO(anglebug.com/389145696): handle arrays of samplers here.

    // If there are any function calls that take array-of-array of opaque uniform parameters, or
    // other opaque uniforms that need special handling in WebGPU, monomorphize the functions by
    // removing said parameters and replacing them in the function body with the call arguments.
    //
    // This  dramatically simplifies future transformations w.r.t to samplers in structs, array of
    //   arrays of opaque types, atomic counters etc.
    if (!compileOptions.useIR)
    {
        UnsupportedFunctionArgsBitSet args{UnsupportedFunctionArgs::StructContainingSamplers,
                                           UnsupportedFunctionArgs::ArrayOfArrayOfSamplerOrImage,
                                           UnsupportedFunctionArgs::AtomicCounter,
                                           UnsupportedFunctionArgs::Image};
        if (!MonomorphizeUnsupportedFunctions(this, root, &getSymbolTable(), args))
        {
            return false;
        }

        if (aggregateTypesUsedForUniforms > 0)
        {
            // Requires MonomorphizeUnsupportedFunctions() to have been run already.
            if (!RewriteStructSamplers(this, root, &getSymbolTable(),
                                       ExtractedSamplerNaming::Index))
            {
                return false;
            }
        }
    }
    else
    {
        // GatherDefaultUniforms below is relying on the sorting of functions and declarations that
        // was otherwise done in MonomorphizeUnsupportedFunctions.  This can be removed once more is
        // ported to IR and no transformation above is inserting a function in the middle of
        // declarations.
        TIntermSequence *original = root->getSequence();

        TIntermSequence replacement;
        TIntermSequence functionDefs;

        // Accumulate non-function-definition declarations in |replacement| and function definitions
        // in |functionDefs|.
        for (TIntermNode *node : *original)
        {
            if (node->getAsFunctionDefinition() || node->getAsFunctionPrototypeNode())
            {
                functionDefs.push_back(node);
            }
            else
            {
                replacement.push_back(node);
            }
        }

        // Append function definitions to |replacement|.
        replacement.insert(replacement.end(), functionDefs.begin(), functionDefs.end());

        // Replace root's sequence with |replacement|.
        root->replaceAllChildren(std::move(replacement));
    }

    // Replace array of array of opaque uniforms with a flattened array.  This is run after
    // MonomorphizeUnsupportedFunctions and RewriteStructSamplers so that it's not possible for an
    // array of array of opaque type to be partially subscripted and passed to a function.
    // TODO(anglebug.com/389145696): Even single-level arrays of samplers are not allowed in WGSL.
    if (!RewriteArrayOfArrayOfOpaqueUniforms(this, root, &getSymbolTable()))
    {
        return false;
    }

    // RewriteStructSamplers should have already run at this point so there are not default
    // uniforms containing samplers, even within a nested struct.
    gl::ShaderType packedShaderType = gl::FromGLenum<gl::ShaderType>(getShaderType());
    if (!GatherDefaultUniforms(this, root, &getSymbolTable(), packedShaderType,
                               ImmutableString(kDefaultUniformBlockVarType),
                               ImmutableString(kDefaultUniformBlockVarName),
                               defaultUniformBlockOut))
    {
        return false;
    }

    // Note: It would be possible to to avoid running this AST modification by outputting
    // interface blocks like structs, with the wrinkle that interface blocks don't need an instance
    // variable name and so this translator would have to generate a new one and keep a map of
    // TInterfaceBlock -> WGSLName in order to output field accesses of the interface block.
    int uniqueStructId = 0;
    if (!ReduceInterfaceBlocks(*this, *root, [&uniqueStructId]() -> ImmutableString {
            return BuildConcatenatedImmutableString("ANGLE_unnamed_interface_block_",
                                                    uniqueStructId++);
        }))
    {
        return false;
    }

    return true;
}

bool TranslatorWGSL::translate(TIntermBlock *root,
                               const ShCompileOptions &compileOptions,
                               PerformanceDiagnostics *perfDiagnostics)
{
    ASSERT(!compileOptions.useIR);
    // TODO(https://issues.angleproject.org/issues/42264589#comment3): remove this, as it is
    // deprecated.
    mValidateASTOptions.validateNoRawFunctionCalls = false;

    if (kOutputTreeBeforeTranslation)
    {
        TInfoSinkBase treeOut;
        std::cout << "Initial tree for shader type "
                  << (getShaderType() == GL_VERTEX_SHADER     ? "vertex shader"
                      : getShaderType() == GL_FRAGMENT_SHADER ? "fragment shader "
                                                              : "unknown")
                  << std::endl;
        OutputTree(root, treeOut);
        std::cout << treeOut.c_str();
    }

    const TVariable *defaultUniformBlock = nullptr;

    if (!preTranslateTreeModifications(root, compileOptions, &defaultUniformBlock))
    {
        return false;
    }

    if (kOutputTreeBeforeTranslation)
    {
        TInfoSinkBase treeOut;
        std::cout << "After preTranslateTreeModifications(): " << std::endl;
        getInfoSink().info.erase();
        OutputTree(root, treeOut);
        std::cout << treeOut.c_str();
    }
    enableValidateNoMoreTransformations();

    RewritePipelineVarOutput rewritePipelineVarOutput(getShaderType());
    WGSLGenerationMetadataForUniforms wgslGenerationMetadataForUniforms;

    // WGSL's main() will need to take parameters or return values if any glsl (input/output)
    // builtin variables are used.
    if (!GenerateMainFunctionAndIOStructs(*this, *root, rewritePipelineVarOutput))
    {
        ANGLE_LOG(ERR) << "Failed to generate WGSL main functions";
        return false;
    }

    TInfoSinkBase &sink = getInfoSink().obj;

    // GLSL allows derivatives to be calculated as long as control flow is dynamically uniform. WGSL
    // triggers a derivative_uniformity diagnostic whenever it cannot statically determine that
    // control flow is uniform, which is by default an error. Since this compiler must implement
    // GLSL semantics, use a global diagnostic filter to turn derivative_uniformity diagnostics into
    // warnings instead of the default error.
    // See https://github.com/gpuweb/gpuweb/issues/3479 and the spec:
    // https://www.w3.org/TR/WGSL/#uniformity
    sink << "diagnostic(warning,derivative_uniformity);\n";

    UniformBlockMetadata uniformBlockMetadata;
    if (!RecordUniformBlockMetadata(root, uniformBlockMetadata))
    {
        ANGLE_LOG(ERR) << "Failed to record uniform block metadata";
        return false;
    }

    TUnorderedSet<TSymbolUniqueId> overloadedFunctions = FindOverloadedFunctions(root);
    WGSLProgramPrelude prelude;

    // Generate the body of the WGSL including the GLSL main() function.
    TInfoSinkBase traverserOutput;
    OutputWGSLTraverser traverser(&traverserOutput, &rewritePipelineVarOutput,
                                  &uniformBlockMetadata, &wgslGenerationMetadataForUniforms,
                                  &overloadedFunctions, &prelude, getShaderType());
    root->traverse(&traverser);

    if (!traverser.unhandledConstruct().empty())
    {
        TInfoSinkBase &infoLog = getInfoSink().info;
        infoLog.prefix(SH_ERROR);
        infoLog << "'" << traverser.unhandledConstruct()
                << "' : not supported by the WGSL translator\n";
        return false;
    }

    // The makeup of the prelude is determined by the traverser, and then must be outputted near the
    // top of the program.
    prelude.outputPrelude(sink);

    // Start writing the output structs that will be referred to by the `traverser`'s output.'
    if (!rewritePipelineVarOutput.OutputStructs(sink))
    {
        ANGLE_LOG(ERR) << "Failed to output pipeline structs";
        return false;
    }

    if (!OutputUniformBlocksAndSamplers(this, root, defaultUniformBlock))
    {
        ANGLE_LOG(ERR) << "Failed to output uniform blocks and samplers";
        return false;
    }

    sink << "\n";
    OutputUniformWrapperStructsAndConversions(sink, wgslGenerationMetadataForUniforms);

    sink << traverser.constructorHelpers().str();

    // The traverser output needs to be in the code after uniform wrapper structs are emitted above,
    // since the traverser code references the wrapper struct types.
    sink << traverserOutput.str();

    // Write the actual WGSL main function, wgslMain(), which calls the GLSL main function.
    if (!rewritePipelineVarOutput.OutputMainFunction(sink))
    {
        ANGLE_LOG(ERR) << "Failed to output WGSL main function";
        return false;
    }

    if (kOutputTranslatedShader)
    {
        std::cout << sink.str();
    }

    return true;
}

bool TranslatorWGSL::shouldFlattenPragmaStdglInvariantAll()
{
    // Not neccesary for WGSL transformation.
    return false;
}
}  // namespace sh
