//
// Copyright 2025 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#ifndef COMPILER_TRANSLATOR_WGSL_WGSL_PROGRAM_PRELUDE_H_
#define COMPILER_TRANSLATOR_WGSL_WGSL_PROGRAM_PRELUDE_H_

#include "compiler/translator/ImmutableString.h"
#include "compiler/translator/InfoSink.h"
#include "compiler/translator/IntermNode.h"
#include "compiler/translator/Operator_autogen.h"
#include "compiler/translator/wgsl/Utils.h"

namespace sh
{
struct WGSLWrapperFunction
{
    ImmutableString prefix;
    ImmutableString suffix;
};

// WGSL has == and != only for scalars and vectors, so the values of the other types are compared
// with functions of the prelude.
bool NeedsEqualFunction(const TType &type);

class WGSLProgramPrelude
{
  public:
    // The wrapper functions take a pointer to the modified value, in the address space of the
    // variable that contains the value.
    WGSLWrapperFunction preIncrement(const TType &preIncrementedType,
                                     WgslPointerAddressSpace addressSpace);
    WGSLWrapperFunction preDecrement(const TType &preDecrementedType,
                                     WgslPointerAddressSpace addressSpace);
    WGSLWrapperFunction postIncrement(const TType &postIncrementedType,
                                      WgslPointerAddressSpace addressSpace);
    WGSLWrapperFunction postDecrement(const TType &postDecrementedType,
                                      WgslPointerAddressSpace addressSpace);

    WGSLWrapperFunction assign(const TType &dest,
                               const TType &src,
                               TOperator op,
                               WgslPointerAddressSpace addressSpace);

    WGSLWrapperFunction matrixDivide(const TType &matrixType);
    WGSLWrapperFunction equal(const TType &type);
    WGSLWrapperFunction notEqual(const TType &type);

    // Returns the name of a function that implements the GLSL built-in function |op| with
    // arguments of the types |argTypes|, for the built-ins that WGSL has no equivalent of.
    ImmutableString builtInFunction(TOperator op,
                                    const TType &returnType,
                                    std::initializer_list<const TType *> argTypes);

    // Returns a runtime expression whose value is the infinity or NaN |value|, as WGSL has no
    // const-expressions of these values.
    ImmutableString nonFiniteFloat(float value);

    void outputPrelude(TInfoSinkBase &sink);

  private:
    using FuncId = uint64_t;

    FuncId registerMatrixDivide(const TType &matrixType);
    FuncId registerEqual(const TType &type);

    FuncId mUniqueFuncId = 0;

    struct BuiltInFunction
    {
        TOperator op;
        TType returnType;
        TVector<TType> argTypes;

        bool operator<(const BuiltInFunction &other) const
        {
            return std::tie(op, returnType, argTypes) <
                   std::tie(other.op, other.returnType, other.argTypes);
        }
    };
    TMap<BuiltInFunction, FuncId> mBuiltInFunctions;

    bool mUsesPositiveInfinity = false;
    bool mUsesNegativeInfinity = false;
    bool mUsesNaN              = false;

    TMap<TType, FuncId> mPreIncrementedTypes;
    TMap<TType, FuncId> mPreDecrementedTypes;
    TMap<TType, FuncId> mPostIncrementedTypes;
    TMap<TType, FuncId> mPostDecrementedTypes;
    TMap<TType, FuncId> mMatrixDivided;
    TMap<TType, FuncId> mEqualTypes;

    struct Assignment
    {
        TType dest;
        TType src;
        TOperator op;

        bool operator<(const Assignment &other) const
        {
            return std::tie(dest, src, op) < std::tie(other.dest, other.src, other.op);
        }
    };
    TMap<Assignment, FuncId> mAssigned;
};
}  // namespace sh

#endif  // COMPILER_TRANSLATOR_WGSL_WGSL_PROGRAM_PRELUDE_H_
