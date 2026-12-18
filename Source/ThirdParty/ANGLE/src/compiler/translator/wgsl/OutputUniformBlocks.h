//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#ifndef COMPILER_TRANSLATOR_WGSL_OUTPUT_UNIFORM_BLOCKS_H_
#define COMPILER_TRANSLATOR_WGSL_OUTPUT_UNIFORM_BLOCKS_H_

#include "compiler/translator/Common.h"
#include "compiler/translator/Compiler.h"
#include "compiler/translator/IntermNode.h"

namespace sh
{

const char kDefaultUniformBlockVarType[]           = "ANGLE_DefaultUniformBlock";
const char kDefaultUniformBlockVarName[]           = "ANGLE_defaultUniformBlock";

enum WgslBindGroupNumbers : uint32_t
{
    kDefaultUniformBlockBindGroup = 0,
    kTextureAndSamplerBindGroup   = 1,
    kDriverUniformBindGroup       = 2,
    kUniformBlockBindGroup        = 3,
    kMaxBindGroup                 = 3
};

const uint32_t kDefaultVertexUniformBlockBinding   = 0;
const uint32_t kDefaultFragmentUniformBlockBinding = 1;

const uint32_t kDriverUniformBlockBinding = 0;

// The translator emits this dummy location, which needs to be replaced when linking the two
// separate shader stages.
const char kTextureSamplerBindingMarker[] = "@group(1) @binding(@@@@@@) var ";
// The translator emits split samplers/textures for GLSL's combined textures/samplers (combined
// textures/samplers are not supported by WGSL). The new variables are prefixed with these
// constants, respectively. Sampler array elements use distinct prefixes so they cannot collide
// with scalar samplers.
const char kAngleSamplerPrefix[]      = "ANGLE_sampler_";
const char kAngleTexturePrefix[]      = "ANGLE_texture_";
const char kAngleArraySamplerPrefix[] = "ANGLE_array_sampler_";
const char kAngleArrayTexturePrefix[] = "ANGLE_array_texture_";
// The translator emits the user uniform blocks with this marker, followed by the name of the block
// and ") var<uniform> ". The backend replaces "@@@@@@-<block name>" with the index of the block in
// the program.
const char kUniformBlockBindingMarker[] = "@group(3) @binding(@@@@@@-";
// The WGSL samplers and textures of the elements of an array of GLSL samplers are named
// ANGLE_sampler_<name>__<index> and ANGLE_texture_<name>__<index>, as WGSL has no arrays of
// samplers and textures. GLSL reserves the identifiers that contain two consecutive underscores.
const char kSamplerArrayElementSeparator[] = "__";

// WGSL has no sampling of the textures of integer formats with a sampler, so the integer samplers
// other than the multisample ones have a texture and no WGSL sampler, and the texture functions
// load the texels that the state of the GL sampler selects (see WGSLProgramPrelude). The state is
// in the elements of the uniform array ANGLE_integerSamplerParams, one for each GL sampler, or
// element of an array of GL samplers, in the order of their bindings. The binding of the array is
// after the bindings of the WGSL samplers and textures, of which there are at most two for each of
// the MAX_COMBINED_TEXTURE_IMAGE_UNITS GL samplers, and it has an element for each of them.
const char kIntegerSamplerParamsVarName[] = "ANGLE_integerSamplerParams";
inline uint32_t GetIntegerSamplerParamsBinding(uint32_t maxCombinedTextureImageUnits)
{
    return maxCombinedTextureImageUnits * 2;
}
// The index of the element of the GL sampler <name> is the constant ANGLE_samplerIndex_<name>,
// which the translator emits with this marker, followed by ANGLE_texture_<name> and ";". The
// backend replaces the marker and the name of the texture with the index.
const char kAngleSamplerIndexPrefix[] = "ANGLE_samplerIndex_";
const char kSamplerIndexMarker[]      = "@@@@@@-sampler-index-";
// An element is a vec4<u32>: x has the wrap modes of the S, T and R coordinates, two bits each,
// and the bit that tells whether the minification filter uses the mipmap. y and z are the bits of
// the f32 TEXTURE_MIN_LOD and TEXTURE_MAX_LOD.
enum IntegerSamplerWrapMode : uint32_t
{
    kIntegerSamplerWrapRepeat         = 0,
    kIntegerSamplerWrapClampToEdge    = 1,
    kIntegerSamplerWrapMirroredRepeat = 2,
};
const uint32_t kIntegerSamplerWrapSShift       = 0;
const uint32_t kIntegerSamplerWrapTShift       = 2;
const uint32_t kIntegerSamplerWrapRShift       = 4;
const uint32_t kIntegerSamplerWrapMask         = 3;
const uint32_t kIntegerSamplerMipmapBit        = 1u << 6;
const uint32_t kIntegerSamplerParamsComponents = 4;

const char kWrappedStructFieldName[] = "elem";

struct UniformBlockMetadata
{
    // A list of structs used anywhere in the uniform address space. These will require special
    // handling (@align() attributes, wrapping of basic types, etc.) to ensure they fit WGSL's
    // uniform layout requirements.
    // The key is TSymbolUniqueId::get().
    TUnorderedSet<int> structsInUniformAddressSpace;
};

// Given a GLSL AST `root`, fills in `outMetadata`, to be used when outputting WGSL.
// If the AST is manipulated after calling this, it may be out of sync with the data recorded in
// `outMetadata`.
bool RecordUniformBlockMetadata(TIntermBlock *root, UniformBlockMetadata &outMetadata);

// Based on the GLSL, some extra WGSL will have to be generated so it can be referenced by
// the WGSL generated by the traverser, This tracks exactly which WGSL snippets will need to be
// generated,
struct WGSLGenerationMetadataForUniforms
{
    // Arrays must have a stride of at least 16 if used in the uniform address spaces. If the array
    // element type doesn't have an aligned size of a multiple of 16 (e.g. f32), the element type
    // must be wrapped in a struct which is then aligned to 16. Adding to
    // `arrayElementTypesInUniforms` will cause `OutputUniformWrapperStructsAndConversions` to
    // generate a WGSL wrapper struct of the form:
    //
    // struct ANGLE_wrapper_f32 {
    //   @align(16) elem : f32;
    // };
    TSet<TType> arrayElementTypesInUniforms;

    // If we need to convert arrays with wrapped element types into arrays with unwrapped element
    // types, the necessary conversions are listed here.
    TSet<TType> arrayElementTypesThatNeedUnwrappingConversions;

    // MatCx2 in a uniform will be represented as array<ANGLE_wrapped_vec2, C> to match std140 (WGSL
    // uniforms pack their matrices a bit tighter). These will have to be converted back to matCx2
    // for all other purposes (e.g. multiplication).
    // If this set isn't empty, ANGLE_wrapped_vec2 will be generated even if it
    // hasn't been yet.
    TSet<TType> outputMatCx2Conversion;

    // Whether a struct in the uniform address space has a matCx2 member, whose type is
    // array<ANGLE_wrapped_vec2, C>, even if no expression reads it.
    bool structsHaveMatCx2InUniforms = false;
};
bool OutputUniformWrapperStructsAndConversions(
    TInfoSinkBase &output,
    const WGSLGenerationMetadataForUniforms &wgslGenerationMetadataForUniforms);

bool IsMatCx2(const TType *type);

ImmutableString MakeUnwrappingArrayConversionFunctionName(const TType *type);
ImmutableString MakeMatCx2ConversionFunctionName(const TType *type);

// Bools and bvecN are represented in WGSL's uniform address space with u32 and uvecN respectively.
// This outputs the beginning of a conversion necessary to convert the bool or bvecN represented by
// `type` into an actual WGSL bool or vecN<bool>. E.g. for regular bools this will output `bool(`.
// The caller is responsible for closing the parentheses, e.g. output <<
// "uniforms.bool_represented_by_u32)";
bool OutputUniformBoolOrBvecConversion(TInfoSinkBase &output, const TType &type);

// Outputs the default uniform block, the driver uniforms, the user uniform blocks, and the split
// samplers and textures. `defaultUniformBlock` is the variable declaring an interface block of
// default uniforms.
bool OutputUniformBlocksAndSamplers(TCompiler *compiler,
                                    TIntermBlock *root,
                                    const TVariable *defaultUniformBlock);

}  // namespace sh

#endif  // COMPILER_TRANSLATOR_WGSL_OUTPUT_UNIFORM_BLOCKS_H_
