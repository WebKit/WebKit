//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#ifndef COMPILER_TRANSLATOR_WGSL_UTILS_H_
#define COMPILER_TRANSLATOR_WGSL_UTILS_H_

#include "compiler/translator/Common.h"
#include "compiler/translator/InfoSink.h"
#include "compiler/translator/IntermNode.h"
#include "compiler/translator/Types.h"

namespace sh
{

// Can be used with TSymbol or TField or TFunc.
template <typename StringStreamType, typename Object>
void WriteNameOf(StringStreamType &output, const Object &namedObject, char userSymbolPrefix)
{
    WriteNameOf(output, namedObject.symbolType(), namedObject.name(), userSymbolPrefix);
}

template <typename StringStreamType>
void WriteNameOf(StringStreamType &output,
                 SymbolType symbolType,
                 const ImmutableString &name,
                 char userSymbolPrefix);

enum class WgslAddressSpace
{
    Uniform,
    NonUniform
};

struct EmitTypeConfig
{
    // If `addressSpace` is WgslAddressSpace::Uniform, all arrays with stride not a multiple of 16
    // will need a wrapper struct for the array element type that is of size a multiple of 16, if
    // the array element type that is not already a struct. This is to satisfy WGSL's uniform
    // address space layout constraints.
    WgslAddressSpace addressSpace = WgslAddressSpace::NonUniform;
};

template <typename StringStreamType>
void WriteWgslBareTypeName(StringStreamType &output,
                           const TType &type,
                           const EmitTypeConfig &config);
template <typename StringStreamType>
void WriteWgslType(StringStreamType &output, const TType &type, const EmitTypeConfig &config);

// GLSL's samplers are split into a separate sampler and texture in WGSL, so two different types
// will be emitted for a single sampler type.
enum class WgslSamplerTypeConfig
{
    Sampler,
    Texture
};

template <typename StringStreamType>
void WriteWgslSamplerType(StringStreamType &output,
                          const TType &type,
                          WgslSamplerTypeConfig samplerType);

// Whether the GL sampler is an integer sampler that has no WGSL sampler, as WGSL samples the
// textures of integer formats with textureLoad() only. Its texture functions emulate the sampling
// with the state of the GL sampler (see kIntegerSamplerParamsVarName), and the cube maps are
// 2D array textures, as textureLoad() can't load from a cube texture.
bool IsIntegerSamplerWithoutWgslSampler(TBasicType type);

// From the type, creates a legal WGSL name for a struct that wraps it.
ImmutableString MakeUniformWrapperStructName(const TType *type);

// Returns true if a `type` in the uniform address space is an array that needs its element type
// wrapped in a struct.
bool ElementTypeNeedsUniformWrapperStruct(bool inUniformAddressSpace, const TType *type);

using GlobalVars = TMap<ImmutableString, TIntermDeclaration *>;
GlobalVars FindGlobalVars(TIntermBlock *root);

enum class WgslPointerAddressSpace
{
    Private,
    Function
};

// Returns the address space of a pointer to the l-value `pointee`.
WgslPointerAddressSpace GetWgslAddressSpaceForPointer(TIntermNode *pointee);
ImmutableString StringForWgslPointerAddressSpace(WgslPointerAddressSpace as);

}  // namespace sh

#endif  // COMPILER_TRANSLATOR_WGSL_UTILS_H_
