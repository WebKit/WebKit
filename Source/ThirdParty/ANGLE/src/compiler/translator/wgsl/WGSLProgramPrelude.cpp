//
// Copyright 2025 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "compiler/translator/wgsl/WGSLProgramPrelude.h"

#include <cmath>

#include "common/log_utils.h"
#include "compiler/translator/BaseTypes.h"
#include "compiler/translator/ImmutableString.h"
#include "compiler/translator/ImmutableStringBuilder.h"
#include "compiler/translator/Operator_autogen.h"
#include "compiler/translator/Symbol.h"
#include "compiler/translator/util.h"
#include "compiler/translator/wgsl/Utils.h"

namespace sh
{

namespace
{
constexpr ImmutableString kEndParanthesis = ImmutableString(")");

void EmitConstructorList(TInfoSinkBase &sink, const TType &type, ImmutableString scalar)
{
    ASSERT(!type.isArray());
    ASSERT(!type.getStruct());

    sink << "(";
    size_t numScalars = 1;
    if (type.isMatrix())
    {
        numScalars = type.getCols() * type.getRows();
    }
    for (size_t i = 0; i < numScalars; i++)
    {
        if (i != 0)
        {
            sink << ", ";
        }
        sink << scalar;
    }
    sink << ")";
}

ImmutableString ConcatId(const char *prefix, uint64_t funcId)
{
    return BuildConcatenatedImmutableString("ANGLE_", prefix, "_", funcId);
}

template <typename T>
uint64_t InsertIntoMapWithUniqueId(uint64_t &idCounter, TMap<T, uint64_t> &map, const T &key)
{
    auto [iterator, inserted] = map.try_emplace(key, idCounter);

    if (inserted)
    {
        idCounter++;
    }

    return iterator->second;
}


const char *GetBuiltInFunctionName(TOperator op)
{
    switch (op)
    {
        case EOpMod:
            return "mod";
        case EOpInverse:
            return "inverse";
        case EOpOuterProduct:
            return "outerProduct";
        case EOpMatrixCompMult:
            return "matrixCompMult";
        case EOpFaceforward:
            return "faceForward";
        case EOpReflect:
            return "reflect";
        case EOpRefract:
            return "refract";
        case EOpBitfieldExtract:
            return "bitfieldExtract";
        case EOpBitfieldInsert:
            return "bitfieldInsert";
        default:
            UNREACHABLE();
            return "";
    }
}

// Outputs the body of a function that implements a GLSL built-in function. The parameters are
// named x, y, z and w.
void OutputBuiltInFunctionBody(TInfoSinkBase &sink,
                               TOperator op,
                               const TType &returnType,
                               const TVector<TType> &argTypes)
{
    switch (op)
    {
        // GLSL ES 3.00 section 8.3 defines mod(x, y) as x - y * floor(x / y), but WGSL defines
        // the % of floats as x - y * trunc(x / y).
        case EOpMod:
            sink << "  return x - y * floor(x / y);\n";
            break;
        // GLSL ES 3.00 section 8.5 defines faceforward(N, I, Nref) as N if dot(Nref, I) < 0 and -N
        // otherwise, reflect(I, N) as I - 2 * dot(N, I) * N, and refract(I, N, eta) as 0 if
        // k = 1 - eta * eta * (1 - dot(N, I) * dot(N, I)) is negative and
        // eta * I - (eta * dot(N, I) + sqrt(k)) * N otherwise. The dot product of floats is their
        // product.
        case EOpFaceforward:
            ASSERT(returnType.isScalar());
            sink << "  return select(-x, x, z * y < 0.0);\n";
            break;
        case EOpReflect:
            ASSERT(returnType.isScalar());
            sink << "  return x - 2.0 * y * x * y;\n";
            break;
        case EOpRefract:
            ASSERT(returnType.isScalar());
            sink << "  let k = 1.0 - z * z * (1.0 - y * x * y * x);\n";
            sink << "  if (k < 0.0) {\n";
            sink << "    return 0.0;\n";
            sink << "  }\n";
            sink << "  return z * x - (z * y * x + sqrt(k)) * y;\n";
            break;
        // matrixCompMult(x, y) multiplies the components of x and y (GLSL ES 3.00 section 8.6),
        // which is the product of each of their columns.
        case EOpMatrixCompMult:
            ASSERT(returnType.isMatrix());
            sink << "  return ";
            WriteWgslType(sink, returnType, {});
            sink << "(";
            for (uint8_t i = 0; i < returnType.getCols(); i++)
            {
                sink << (i == 0 ? "" : ", ") << "x[" << static_cast<int>(i) << "] * y["
                     << static_cast<int>(i) << "]";
            }
            sink << ");\n";
            break;
        // outerProduct(c, r) is the matrix product of the column vector c and the row vector r
        // (GLSL ES 3.00 section 8.6), whose column i is c * r[i].
        case EOpOuterProduct:
            ASSERT(returnType.isMatrix());
            sink << "  return ";
            WriteWgslType(sink, returnType, {});
            sink << "(";
            for (uint8_t i = 0; i < returnType.getCols(); i++)
            {
                sink << (i == 0 ? "" : ", ") << "x * y[" << static_cast<int>(i) << "]";
            }
            sink << ");\n";
            break;
        // inverse(m) is the inverse of the square matrix m, undefined if m is singular (GLSL
        // ES 3.00 section 8.6). It is the adjugate of m divided by the determinant of m.
        case EOpInverse:
            ASSERT(returnType.isMatrix() && returnType.getCols() == returnType.getRows());
            switch (returnType.getCols())
            {
                case 2:
                    sink << R"(  let d = x[0][0] * x[1][1] - x[1][0] * x[0][1];
  return mat2x2<f32>(x[1][1], -x[0][1], -x[1][0], x[0][0]) * (1.0 / d);
)";
                    break;
                case 3:
                    // The rows of the adjugate are the cross products of the columns of m.
                    sink << R"(  let r0 = cross(x[1], x[2]);
  let r1 = cross(x[2], x[0]);
  let r2 = cross(x[0], x[1]);
  return transpose(mat3x3<f32>(r0, r1, r2)) * (1.0 / dot(x[0], r0));
)";
                    break;
                case 4:
                    // The cofactors are computed from the 2x2 minors of the first two columns,
                    // b00-b05, and of the last two columns, b06-b11.
                    sink << R"(  let b00 = x[0][0] * x[1][1] - x[0][1] * x[1][0];
  let b01 = x[0][0] * x[1][2] - x[0][2] * x[1][0];
  let b02 = x[0][0] * x[1][3] - x[0][3] * x[1][0];
  let b03 = x[0][1] * x[1][2] - x[0][2] * x[1][1];
  let b04 = x[0][1] * x[1][3] - x[0][3] * x[1][1];
  let b05 = x[0][2] * x[1][3] - x[0][3] * x[1][2];
  let b06 = x[2][0] * x[3][1] - x[2][1] * x[3][0];
  let b07 = x[2][0] * x[3][2] - x[2][2] * x[3][0];
  let b08 = x[2][0] * x[3][3] - x[2][3] * x[3][0];
  let b09 = x[2][1] * x[3][2] - x[2][2] * x[3][1];
  let b10 = x[2][1] * x[3][3] - x[2][3] * x[3][1];
  let b11 = x[2][2] * x[3][3] - x[2][3] * x[3][2];
  let d = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
  return mat4x4<f32>(
      x[1][1] * b11 - x[1][2] * b10 + x[1][3] * b09,
      x[0][2] * b10 - x[0][1] * b11 - x[0][3] * b09,
      x[3][1] * b05 - x[3][2] * b04 + x[3][3] * b03,
      x[2][2] * b04 - x[2][1] * b05 - x[2][3] * b03,
      x[1][2] * b08 - x[1][0] * b11 - x[1][3] * b07,
      x[0][0] * b11 - x[0][2] * b08 + x[0][3] * b07,
      x[3][2] * b02 - x[3][0] * b05 - x[3][3] * b01,
      x[2][0] * b05 - x[2][2] * b02 + x[2][3] * b01,
      x[1][0] * b10 - x[1][1] * b08 + x[1][3] * b06,
      x[0][1] * b08 - x[0][0] * b10 - x[0][3] * b06,
      x[3][0] * b04 - x[3][1] * b02 + x[3][3] * b00,
      x[2][1] * b02 - x[2][0] * b04 - x[2][3] * b00,
      x[1][1] * b07 - x[1][0] * b09 - x[1][2] * b06,
      x[0][0] * b09 - x[0][1] * b07 + x[0][2] * b06,
      x[3][1] * b01 - x[3][0] * b03 - x[3][2] * b00,
      x[2][0] * b03 - x[2][1] * b01 + x[2][2] * b00) * (1.0 / d);
)";
                    break;
                default:
                    UNREACHABLE();
            }
            break;
        // The offset and bits arguments of bitfieldExtract() and bitfieldInsert() are ints (GLSL ES
        // 3.10 section 8.8), and those of extractBits() and insertBits() are u32. GLSL leaves the
        // result undefined if they are negative or if their sum is greater than 32, for which WGSL
        // clamps them.
        case EOpBitfieldExtract:
            sink << "  return extractBits(x, u32(y), u32(z));\n";
            break;
        case EOpBitfieldInsert:
            sink << "  return insertBits(x, y, u32(z), u32(w));\n";
            break;
        default:
            UNREACHABLE();
    }
}
}  // namespace

bool NeedsEqualFunction(const TType &type)
{
    return type.isArray() || type.getStruct() || type.isMatrix();
}

WGSLWrapperFunction WGSLProgramPrelude::preIncrement(const TType &incrementedType,
                                                     WgslPointerAddressSpace addressSpace)
{
    ASSERT(incrementedType.getBasicType() == EbtInt || incrementedType.getBasicType() == EbtUInt ||
           incrementedType.getBasicType() == EbtFloat);

    uint64_t uniqueId =
        InsertIntoMapWithUniqueId(mUniqueFuncId, mPreIncrementedTypes, incrementedType);
    switch (addressSpace)
    {
        case WgslPointerAddressSpace::Function:
            return {BuildConcatenatedImmutableString(ConcatId("preIncFunc", uniqueId), "(&"),
                    kEndParanthesis};
        case WgslPointerAddressSpace::Private:
            return {BuildConcatenatedImmutableString(ConcatId("preIncPriv", uniqueId), "(&"),
                    kEndParanthesis};
    }
}

WGSLWrapperFunction WGSLProgramPrelude::preDecrement(const TType &decrementedType,
                                                     WgslPointerAddressSpace addressSpace)
{
    uint64_t uniqueId =
        InsertIntoMapWithUniqueId(mUniqueFuncId, mPreDecrementedTypes, decrementedType);

    switch (addressSpace)
    {
        case WgslPointerAddressSpace::Function:
            return {BuildConcatenatedImmutableString(ConcatId("preDecFunc", uniqueId), "(&"),
                    kEndParanthesis};
        case WgslPointerAddressSpace::Private:
            return {BuildConcatenatedImmutableString(ConcatId("preDecPriv", uniqueId), "(&"),
                    kEndParanthesis};
    }
}

WGSLWrapperFunction WGSLProgramPrelude::postIncrement(const TType &incrementedType,
                                                      WgslPointerAddressSpace addressSpace)
{
    uint64_t uniqueId =
        InsertIntoMapWithUniqueId(mUniqueFuncId, mPostIncrementedTypes, incrementedType);

    switch (addressSpace)
    {
        case WgslPointerAddressSpace::Function:
            return {BuildConcatenatedImmutableString(ConcatId("postIncFunc", uniqueId), "(&"),
                    kEndParanthesis};
        case WgslPointerAddressSpace::Private:
            return {BuildConcatenatedImmutableString(ConcatId("postIncPriv", uniqueId), "(&"),
                    kEndParanthesis};
    }
}

WGSLWrapperFunction WGSLProgramPrelude::postDecrement(const TType &decrementedType,
                                                      WgslPointerAddressSpace addressSpace)
{
    uint64_t uniqueId =
        InsertIntoMapWithUniqueId(mUniqueFuncId, mPostDecrementedTypes, decrementedType);

    switch (addressSpace)
    {
        case WgslPointerAddressSpace::Function:
            return {BuildConcatenatedImmutableString(ConcatId("postDecFunc", uniqueId), "(&"),
                    kEndParanthesis};
        case WgslPointerAddressSpace::Private:
            return {BuildConcatenatedImmutableString(ConcatId("postDecPriv", uniqueId), "(&"),
                    kEndParanthesis};
    }
}

WGSLWrapperFunction WGSLProgramPrelude::assign(const TType &dest,
                                               const TType &src,
                                               TOperator op,
                                               WgslPointerAddressSpace addressSpace)
{
    if (op == EOpDivAssign && dest.isMatrix())
    {
        ASSERT(src.isMatrix());
        // Register the matrix division function that the assignment function calls.
        registerMatrixDivide(dest);
    }
    uint64_t uniqueId = InsertIntoMapWithUniqueId(mUniqueFuncId, mAssigned, {dest, src, op});

    switch (addressSpace)
    {
        case WgslPointerAddressSpace::Function:
            return {BuildConcatenatedImmutableString(ConcatId("assignFunc", uniqueId), "(&"),
                    kEndParanthesis};
        case WgslPointerAddressSpace::Private:
            return {BuildConcatenatedImmutableString(ConcatId("assignPriv", uniqueId), "(&"),
                    kEndParanthesis};
    }
}

WGSLProgramPrelude::FuncId WGSLProgramPrelude::registerMatrixDivide(const TType &matrixType)
{
    ASSERT(matrixType.isMatrix());

    return InsertIntoMapWithUniqueId(mUniqueFuncId, mMatrixDivided, matrixType);
}

WGSLWrapperFunction WGSLProgramPrelude::matrixDivide(const TType &matrixType)
{
    return {BuildConcatenatedImmutableString(
                ConcatId("matrixDiv", registerMatrixDivide(matrixType)), "("),
            kEndParanthesis};
}

WGSLProgramPrelude::FuncId WGSLProgramPrelude::registerEqual(const TType &type)
{
    ASSERT(NeedsEqualFunction(type));

    if (auto iterator = mEqualTypes.find(type); iterator != mEqualTypes.end())
    {
        return iterator->second;
    }
    const FuncId id = mUniqueFuncId++;
    mEqualTypes.emplace(type, id);

    if (type.isArray())
    {
        TType elementType = type;
        elementType.toArrayElementType();
        if (NeedsEqualFunction(elementType))
        {
            registerEqual(elementType);
        }
    }
    else if (const TStructure *structure = type.getStruct())
    {
        for (const TField *field : structure->fields())
        {
            if (NeedsEqualFunction(*field->type()))
            {
                registerEqual(*field->type());
            }
        }
    }
    return id;
}

WGSLWrapperFunction WGSLProgramPrelude::equal(const TType &type)
{
    return {BuildConcatenatedImmutableString(ConcatId("equal", registerEqual(type)), "("),
            kEndParanthesis};
}

WGSLWrapperFunction WGSLProgramPrelude::notEqual(const TType &type)
{
    return {BuildConcatenatedImmutableString("!", ConcatId("equal", registerEqual(type)), "("),
            kEndParanthesis};
}

ImmutableString WGSLProgramPrelude::builtInFunction(TOperator op,
                                                    const TType &returnType,
                                                    std::initializer_list<const TType *> argTypes)
{
    BuiltInFunction function{op, returnType, {}};
    for (const TType *argType : argTypes)
    {
        if (argType)
        {
            function.argTypes.push_back(*argType);
        }
    }
    const FuncId id = InsertIntoMapWithUniqueId(mUniqueFuncId, mBuiltInFunctions, function);
    return ConcatId(GetBuiltInFunctionName(op), id);
}

// WGSL rejects the const-expressions that evaluate to infinities and NaNs (WGSL section 15.7.2),
// and so the literals and bitcasts of constants that would. The bit patterns of these values are
// read from private variables instead, which makes them runtime expressions.
constexpr char kPositiveInfinityBits[] = "ANGLE_positiveInfinityBits";
constexpr char kNegativeInfinityBits[] = "ANGLE_negativeInfinityBits";
constexpr char kNaNBits[]              = "ANGLE_NaNBits";

ImmutableString WGSLProgramPrelude::nonFiniteFloat(float value)
{
    ASSERT(!std::isfinite(value));
    const char *bits;
    if (std::isnan(value))
    {
        mUsesNaN = true;
        bits     = kNaNBits;
    }
    else if (value > 0)
    {
        mUsesPositiveInfinity = true;
        bits                  = kPositiveInfinityBits;
    }
    else
    {
        mUsesNegativeInfinity = true;
        bits                  = kNegativeInfinityBits;
    }
    return BuildConcatenatedImmutableString("bitcast<f32>(", bits, ")");
}

void WGSLProgramPrelude::outputPrelude(TInfoSinkBase &sink)
{
    if (mUsesPositiveInfinity)
    {
        sink << "var<private> " << kPositiveInfinityBits << " : u32 = 0x7f800000u;\n";
    }
    if (mUsesNegativeInfinity)
    {
        sink << "var<private> " << kNegativeInfinityBits << " : u32 = 0xff800000u;\n";
    }
    if (mUsesNaN)
    {
        sink << "var<private> " << kNaNBits << " : u32 = 0x7fc00000u;\n";
    }

    auto genPreIncOrDec = [&](ImmutableString addressSpace, const TType &type, ImmutableString op,
                              ImmutableString funcName) {
        TStringStream typeStr;
        WriteWgslType(typeStr, type, {});

        sink << "fn " << funcName << "(x : ptr<" << addressSpace << ", " << typeStr.str()
             << ">) -> " << typeStr.str() << " {\n";
        sink << "  (*x) " << op << " " << typeStr.str();
        EmitConstructorList(sink, type, ImmutableString("1"));
        sink << ";\n";
        sink << "  return *x;\n";
        sink << "}\n";
    };
    for (const std::pair<const TType, FuncId> &elem : mPreIncrementedTypes)
    {

        // NOTE: it's easiest just to generate increments and decrements functions for variables
        // that live in either the function-local scope or the module-local scope. TType holds a
        // qualifier, but its operator== and operator< ignore the qualifier. We could keep track of
        // the qualifiers used but that's overkill.
        genPreIncOrDec(ImmutableString("private"), elem.first, ImmutableString("+="),
                       ConcatId("preIncPriv", elem.second));
        genPreIncOrDec(ImmutableString("function"), elem.first, ImmutableString("+="),
                       ConcatId("preIncFunc", elem.second));
    }
    for (const std::pair<const TType, FuncId> &elem : mPreDecrementedTypes)
    {

        // NOTE: it's easiest just to generate increments and decrements functions for variables
        // that live in either the function-local scope or the module-local scope. TType holds a
        // qualifier, but its operator== and operator< ignore the qualifier. We could keep track of
        // the qualifiers used but that's overkill.
        genPreIncOrDec(ImmutableString("private"), elem.first, ImmutableString("-="),
                       ConcatId("preDecPriv", elem.second));
        genPreIncOrDec(ImmutableString("function"), elem.first, ImmutableString("-="),
                       ConcatId("preDecFunc", elem.second));
    }

    auto genPostIncOrDec = [&](ImmutableString addressSpace, const TType &type, ImmutableString op,
                               ImmutableString funcName) {
        TStringStream typeStr;
        WriteWgslType(typeStr, type, {});

        sink << "fn " << funcName << "(x : ptr<" << addressSpace << ", " << typeStr.str()
             << ">) -> " << typeStr.str() << " {\n";
        sink << "  var old = *x;\n";
        sink << "  (*x) " << op << " " << typeStr.str();
        EmitConstructorList(sink, type, ImmutableString("1"));
        sink << ";\n";
        sink << "  return old;\n";
        sink << "}\n";
    };
    for (const std::pair<const TType, FuncId> &elem : mPostIncrementedTypes)
    {
        // NOTE: it's easiest just to generate increments and decrements functions for variables
        // that live in either the function-local scope or the module-local scope. TType holds a
        // qualifier, but its operator== and operator< ignore the qualifier. We could keep track of
        // the qualifiers used but that's overkill.
        genPostIncOrDec(ImmutableString("private"), elem.first, ImmutableString("+="),
                        ConcatId("postIncPriv", elem.second));
        genPostIncOrDec(ImmutableString("function"), elem.first, ImmutableString("+="),
                        ConcatId("postIncFunc", elem.second));
    }
    for (const std::pair<const TType, FuncId> &elem : mPostDecrementedTypes)
    {
        // NOTE: it's easiest just to generate increments and decrements functions for variables
        // that live in either the function-local scope or the module-local scope. TType holds a
        // qualifier, but its operator== and operator< ignore the qualifier. We could keep track of
        // the qualifiers used but that's overkill.
        genPostIncOrDec(ImmutableString("private"), elem.first, ImmutableString("-="),
                        ConcatId("postDecPriv", elem.second));
        genPostIncOrDec(ImmutableString("function"), elem.first, ImmutableString("-="),
                        ConcatId("postDecFunc", elem.second));
    }

    for (const auto &assigned : mAssigned)
    {
        auto genAssignment = [&](ImmutableString addressSpace, ImmutableString funcName) {
            TStringStream destTypeStr;
            WriteWgslType(destTypeStr, assigned.first.dest, {});
            TStringStream srcTypeStr;
            WriteWgslType(srcTypeStr, assigned.first.src, {});

            sink << "fn " << funcName << "(dest : ptr<" << addressSpace << ", " << destTypeStr.str()
                 << ">, src : " << srcTypeStr.str() << ") -> " << destTypeStr.str() << "  {\n";
            if (assigned.first.op == EOpDivAssign && assigned.first.dest.isMatrix())
            {
                sink << "  *dest = "
                     << ConcatId("matrixDiv", mMatrixDivided.at(assigned.first.dest))
                     << "(*dest, src);\n";
            }
            else
            {
                sink << "  *dest " << GetOperatorString(assigned.first.op) << " src;\n";
            }
            sink << "  return *dest;\n";
            sink << "}\n";
        };
        genAssignment(ImmutableString("private"), ConcatId("assignPriv", assigned.second));
        genAssignment(ImmutableString("function"), ConcatId("assignFunc", assigned.second));
    }

    for (const std::pair<const TType, FuncId> &elem : mMatrixDivided)
    {
        TStringStream typeStr;
        WriteWgslType(typeStr, elem.first, {});

        sink << "fn " << ConcatId("matrixDiv", elem.second) << "(a : " << typeStr.str()
             << ", b : " << typeStr.str() << ") -> " << typeStr.str() << " {\n";
        sink << "  return " << typeStr.str() << "(";
        for (int i = 0; i < elem.first.getCols(); i++)
        {
            if (i != 0)
            {
                sink << ", ";
            }
            sink << "a[" << i << "] / b[" << i << "]";
        }
        sink << ");\n";
        sink << "}\n";
    }

    auto writeEqual = [&](const TType &type, const TString &lhs, const TString &rhs) {
        if (NeedsEqualFunction(type))
        {
            sink << ConcatId("equal", mEqualTypes.at(type)) << "(" << lhs << ", " << rhs << ")";
        }
        else if (type.isVector())
        {
            sink << "all(" << lhs << " == " << rhs << ")";
        }
        else
        {
            sink << lhs << " == " << rhs;
        }
    };
    for (const std::pair<const TType, FuncId> &elem : mEqualTypes)
    {
        const TType &type = elem.first;
        TStringStream typeStr;
        WriteWgslType(typeStr, type, {});

        sink << "fn " << ConcatId("equal", elem.second) << "(a : " << typeStr.str()
             << ", b : " << typeStr.str() << ") -> bool {\n";
        if (type.isArray())
        {
            // Arrays are equal if all of their elements are (GLSL ES 3.00 section 5.7).
            TType elementType = type;
            elementType.toArrayElementType();
            sink << "  for (var i = 0u; i < " << type.getOutermostArraySize() << "u; i++) {\n";
            sink << "    if (!(";
            writeEqual(elementType, TString("a[i]"), TString("b[i]"));
            sink << ")) {\n";
            sink << "      return false;\n";
            sink << "    }\n";
            sink << "  }\n";
            sink << "  return true;\n";
        }
        else if (const TStructure *structure = type.getStruct())
        {
            sink << "  return ";
            bool isFirstField = true;
            for (const TField *field : structure->fields())
            {
                TStringStream fieldName;
                WriteNameOf(fieldName, field->symbolType(), field->name(), kUserVariableNamePrefix);

                if (!isFirstField)
                {
                    sink << " && ";
                }
                isFirstField = false;
                writeEqual(*field->type(), TString("a.") + fieldName.str(),
                           TString("b.") + fieldName.str());
            }
            sink << ";\n";
        }
        else
        {
            ASSERT(type.isMatrix());
            sink << "  return ";
            for (int i = 0; i < type.getCols(); i++)
            {
                if (i != 0)
                {
                    sink << " && ";
                }
                sink << "all(a[" << i << "] == b[" << i << "])";
            }
            sink << ";\n";
        }
        sink << "}\n";
    }

    for (const std::pair<const BuiltInFunction, FuncId> &elem : mBuiltInFunctions)
    {
        const BuiltInFunction &function     = elem.first;
        constexpr const char *kParamNames[] = {"x", "y", "z", "w"};
        ASSERT(function.argTypes.size() <= std::size(kParamNames));

        sink << "fn " << ConcatId(GetBuiltInFunctionName(function.op), elem.second) << "(";
        for (size_t i = 0; i < function.argTypes.size(); i++)
        {
            if (i != 0)
            {
                sink << ", ";
            }
            sink << kParamNames[i] << " : ";
            WriteWgslType(sink, function.argTypes[i], {});
        }
        sink << ") -> ";
        WriteWgslType(sink, function.returnType, {});
        sink << " {\n";
        OutputBuiltInFunctionBody(sink, function.op, function.returnType, function.argTypes);
        sink << "}\n";
    }
}

}  // namespace sh
