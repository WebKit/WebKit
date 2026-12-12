//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "compiler/translator/wgsl/RewritePipelineVariables.h"

#include <iostream>
#include <string>
#include <utility>

#include "GLES2/gl2.h"
#include "GLSLANG/ShaderLang.h"
#include "GLSLANG/ShaderVars.h"
#include "anglebase/no_destructor.h"
#include "common/angleutils.h"
#include "common/log_utils.h"
#include "compiler/translator/Common.h"
#include "compiler/translator/ImmutableString.h"
#include "compiler/translator/ImmutableStringBuilder.h"
#include "compiler/translator/IntermNode.h"
#include "compiler/translator/OutputTree.h"
#include "compiler/translator/Symbol.h"
#include "compiler/translator/SymbolUniqueId.h"
#include "compiler/translator/Types.h"
#include "compiler/translator/tree_util/BuiltIn_autogen.h"
#include "compiler/translator/tree_util/FindMain.h"
#include "compiler/translator/tree_util/ReplaceVariable.h"
#include "compiler/translator/util.h"
#include "compiler/translator/wgsl/Utils.h"

namespace sh
{

namespace
{

const bool kOutputVariableUses = false;

struct LocationAnnotation
{
    // Most variables will not be assigned a location until link time, but some variables (like
    // gl_FragColor) imply an output location.
    int location = -1;
};
struct BuiltinAnnotation
{
    ImmutableString wgslBuiltinName;
};
struct NoAnnotation
{};

using PipelineAnnotation = std::variant<LocationAnnotation, BuiltinAnnotation, NoAnnotation>;

enum class IOType
{
    Input,
    Output
};

struct GlslToWgslBuiltinMapping
{
    ImmutableString glslBuiltinName{nullptr};
    PipelineAnnotation wgslPipelineAnnotation;
    IOType ioType;
    const TVariable *builtinVar;
    // The type from the WGSL spec that corresponds to `wgslPipelineAnnotation`.
    ImmutableString wgslBuiltinType{nullptr};
    // The type that is expected by the shader in the AST, i.e. the type of `builtinVar`. If
    // nullptr, is the same as `wgslBuiltinType`.
    // TODO(anglebug.com/42267100): delete this and convert `builtinVar`'s type to a WGSL type.
    ImmutableString wgslTypeExpectedByShader{nullptr};
    // A function to apply that does one of two thing:
    //   1. for an input builtin: converts the builtin, as supplied by WGPU, into the variable that
    //   the GLSL shader expects.
    //   2. for an output builtin: converts the output variable from the GLSL shader into the
    //   builtin supplied back to WGPU.
    // Can be nullptr for no conversion.
    ImmutableString conversionFunc{nullptr};
};

bool GetWgslBuiltinName(std::string glslBuiltinName,
                        GLenum shaderType,
                        GlslToWgslBuiltinMapping *outMapping)
{
    static const angle::base::NoDestructor<angle::HashMap<std::string, GlslToWgslBuiltinMapping>>
        kGlslBuiltinToWgslBuiltinVertex(
            {{"gl_VertexID",
              GlslToWgslBuiltinMapping{ImmutableString("gl_VertexID"),
                                       BuiltinAnnotation{ImmutableString("vertex_index")},
                                       IOType::Input, BuiltInVariable::gl_VertexID(),
                                       ImmutableString("u32"), ImmutableString("i32"),
                                       ImmutableString("i32")}},
             {"gl_InstanceID",
              GlslToWgslBuiltinMapping{ImmutableString("gl_InstanceID"),
                                       BuiltinAnnotation{ImmutableString("instance_index")},
                                       IOType::Input, BuiltInVariable::gl_InstanceID(),
                                       ImmutableString("u32"), ImmutableString("i32"),
                                       ImmutableString("i32")}},
             {"gl_Position",
              GlslToWgslBuiltinMapping{
                  ImmutableString("gl_Position"), BuiltinAnnotation{ImmutableString("position")},
                  IOType::Output, BuiltInVariable::gl_Position(), ImmutableString("vec4<f32>"),
                  ImmutableString(nullptr), ImmutableString(nullptr)}},
             {"gl_PointSize",
              GlslToWgslBuiltinMapping{ImmutableString("gl_PointSize"), NoAnnotation{},
                                       IOType::Output, BuiltInVariable::gl_PointSize(),
                                       ImmutableString("f32"), ImmutableString(nullptr),
                                       ImmutableString(nullptr)}},
             // TODO(anglebug.com/42267100): might have to emulate clip_distances, see
             // Metal's
             // https://source.chromium.org/chromium/chromium/src/+/main:third_party/angle/src/compiler/translator/msl/TranslatorMSL.cpp?q=symbol%3A%5Cbsh%3A%3AEmulateClipDistanceVaryings%5Cb%20case%3Ayes
             {"gl_ClipDistance",
              GlslToWgslBuiltinMapping{ImmutableString("gl_ClipDistance"),
                                       BuiltinAnnotation{ImmutableString("clip_distances")},
                                       IOType::Output, nullptr, ImmutableString("TODO"),
                                       ImmutableString(nullptr), ImmutableString(nullptr)}}});
    static const angle::base::NoDestructor<angle::HashMap<std::string, GlslToWgslBuiltinMapping>>
        kGlslBuiltinToWgslBuiltinFragment({
            {"gl_FragCoord",
             GlslToWgslBuiltinMapping{ImmutableString("gl_FragCoord"),
                                      BuiltinAnnotation{ImmutableString("position")}, IOType::Input,
                                      BuiltInVariable::gl_FragCoord(), ImmutableString("vec4<f32>"),
                                      ImmutableString(nullptr), ImmutableString(nullptr)}},
            {"gl_FrontFacing",
             GlslToWgslBuiltinMapping{ImmutableString("gl_FrontFacing"),
                                      BuiltinAnnotation{ImmutableString("front_facing")},
                                      IOType::Input, BuiltInVariable::gl_FrontFacing(),
                                      ImmutableString("bool"), ImmutableString(nullptr),
                                      ImmutableString(nullptr)}},
            {"gl_SampleID",
             GlslToWgslBuiltinMapping{
                 ImmutableString("gl_SampleID"), BuiltinAnnotation{ImmutableString("sample_index")},
                 IOType::Input, BuiltInVariable::gl_SampleID(), ImmutableString("u32"),
                 ImmutableString("i32"), ImmutableString("i32")}},
            // Just translate FragColor into a location = 0 out variable.
            // TODO(anglebug.com/42267100): maybe ASSERT that there are no user-defined output
            // variables? Is it possible for there to be other output variables when using
            // FragColor?
            {"gl_FragColor",
             GlslToWgslBuiltinMapping{ImmutableString("gl_FragColor"), LocationAnnotation{0},
                                      IOType::Output, BuiltInVariable::gl_FragColor(),
                                      ImmutableString("vec4<f32>"), ImmutableString(nullptr),
                                      ImmutableString(nullptr)}},
            {"gl_FragDepth",
             GlslToWgslBuiltinMapping{
                 ImmutableString("gl_FragDepth"), BuiltinAnnotation{ImmutableString("frag_depth")},
                 IOType::Output, BuiltInVariable::gl_FragDepth(), ImmutableString("f32"),
                 ImmutableString(nullptr), ImmutableString(nullptr)}},
            // gl_FragDepthEXT of EXT_frag_depth is the gl_FragDepth of ESSL 1.00.
            {"gl_FragDepthEXT",
             GlslToWgslBuiltinMapping{ImmutableString("gl_FragDepthEXT"),
                                      BuiltinAnnotation{ImmutableString("frag_depth")},
                                      IOType::Output, BuiltInVariable::gl_FragDepthEXT(),
                                      ImmutableString("f32"), ImmutableString(nullptr),
                                      ImmutableString(nullptr)}},
        });
    // gl_FragData, gl_SampleMaskIn and gl_SampleMask are arrays, which WGSL does not allow in the
    // input and output structs of an entry point, so they are handled by
    // RewritePipelineVarOutputBuilder::GenerateForFragData() and GenerateForSampleMask().
    // gl_SamplePosition has no WGSL built-in, and TranslatorWGSL computes it from gl_SampleID.

    if (shaderType == GL_VERTEX_SHADER)
    {
        auto it = kGlslBuiltinToWgslBuiltinVertex->find(glslBuiltinName);
        if (it == kGlslBuiltinToWgslBuiltinVertex->end())
        {
            return false;
        }
        *outMapping = it->second;
        return true;
    }
    else if (shaderType == GL_FRAGMENT_SHADER)
    {
        auto it = kGlslBuiltinToWgslBuiltinFragment->find(glslBuiltinName);
        if (it == kGlslBuiltinToWgslBuiltinFragment->end())
        {
            return false;
        }
        *outMapping = it->second;
        return true;
    }
    else
    {
        UNREACHABLE();
        return false;
    }
}

ImmutableString CreateNameToReplaceBuiltin(ImmutableString glslBuiltinName)
{
    ImmutableStringBuilder newName(glslBuiltinName.length() + 1);
    newName << glslBuiltinName << '_';
    return newName;
}

}  // namespace

// Friended by RewritePipelineVarOutput
class RewritePipelineVarOutputBuilder
{
  public:
    static bool GenerateMainFunctionAndIOStructs(TCompiler &compiler,
                                                 TIntermBlock &root,
                                                 RewritePipelineVarOutput &outVarReplacements);

  private:
    static bool GeneratePipelineStructStrings(
        RewritePipelineVarOutput::WgslIOBlock *ioblock,
        RewritePipelineVarOutput::RewrittenVarSet *varsToReplace,
        ImmutableString toStruct,
        ImmutableString fromStruct,
        const std::vector<ShaderVariable> &shaderVars,
        const GlobalVars &globalVars,
        TCompiler &compiler,
        IOType ioType,
        const std::string &debugString);

    static bool GenerateForBuiltinVar(RewritePipelineVarOutput::WgslIOBlock *ioblock,
                                      RewritePipelineVarOutput::RewrittenVarSet *varsToReplace,
                                      ImmutableString toStruct,
                                      ImmutableString fromStruct,
                                      TCompiler &compiler,
                                      IOType ioType,
                                      const std::string &shaderVarName)
    {

        GlslToWgslBuiltinMapping wgslName;
        if (!GetWgslBuiltinName(shaderVarName, compiler.getShaderType(), &wgslName))
        {
            return false;
        }

        const TVariable *varToReplace = wgslName.builtinVar;

        // GLSL ES 3.00 section 7.2 declares gl_FragCoord as highp, and GLSL ES 1.00 section 7.2 as
        // mediump, so each version has a variable of its own.
        if (varToReplace == BuiltInVariable::gl_FragCoord() && compiler.getShaderVersion() >= 300)
        {
            varToReplace = BuiltInVariable::gl_FragCoord300();
        }

        if (varToReplace == nullptr)
        {
            // Should be declared somewhere as a symbol.
            // TODO(anglebug.com/42267100): Not sure if this ever actually occurs. Will this
            // TVariable also have a declaration? Are there any gl_ variable that require or
            // even allow declaration?
            varToReplace = static_cast<const TVariable *>(compiler.getSymbolTable().findBuiltIn(
                ImmutableString(wgslName.glslBuiltinName), compiler.getShaderVersion()));
            if (kOutputVariableUses)
            {
                std::cout << "Var " << shaderVarName
                          << " did not have a BuiltIn var but does have a builtin in the symbol "
                             "table"
                          << std::endl;
            }
        }

        ASSERT(ioType == wgslName.ioType);

        varsToReplace->insert(varToReplace->uniqueId().get());

        ImmutableString builtinReplacement = CreateNameToReplaceBuiltin(wgslName.glslBuiltinName);

        // E.g. `gl_VertexID_ : i32`.
        ImmutableString globalType = wgslName.wgslTypeExpectedByShader.empty()
                                         ? wgslName.wgslBuiltinType
                                         : wgslName.wgslTypeExpectedByShader;
        ImmutableString globalStructVar =
            BuildConcatenatedImmutableString(builtinReplacement, " : ", globalType, ",");
        ioblock->angleGlobalMembers.push_back(globalStructVar);

        if (auto *builtinAnnotation =
                std::get_if<BuiltinAnnotation>(&wgslName.wgslPipelineAnnotation))
        {
            // E.g. `@builtin(vertex_index) gl_VertexID_ : u32,`.
            const char *builtinAnnotationStart = "@builtin(";
            const char *builtinAnnotationEnd   = ") ";
            ImmutableString annotatedStructVar = BuildConcatenatedImmutableString(
                builtinAnnotationStart, builtinAnnotation->wgslBuiltinName, builtinAnnotationEnd,
                builtinReplacement, " : ", wgslName.wgslBuiltinType, ",");
            ioblock->angleAnnotatedMembers.push_back(annotatedStructVar);
        }
        else if (auto *locationAnnotation =
                     std::get_if<LocationAnnotation>(&wgslName.wgslPipelineAnnotation))
        {
            ASSERT(locationAnnotation->location == 0);
            // E.g. `@location(0) gl_FragColor_ : vec4<f32>,`.
            const char *locationAnnotationStr  = "@location(0) ";
            ImmutableString annotatedStructVar = BuildConcatenatedImmutableString(
                locationAnnotationStr, builtinReplacement, " : ", wgslName.wgslBuiltinType, ",");
            ioblock->angleAnnotatedMembers.push_back(annotatedStructVar);
        }
        else
        {
            ASSERT(std::get_if<NoAnnotation>(&wgslName.wgslPipelineAnnotation));
        }

        if (!std::get_if<NoAnnotation>(&wgslName.wgslPipelineAnnotation))
        {
            // E.g. `ANGLE_input_global.gl_VertexID_ = u32(ANGLE_input_annotated.gl_VertexID_);`
            ImmutableString conversion(nullptr);
            if (wgslName.conversionFunc.empty())
            {
                conversion =
                    BuildConcatenatedImmutableString(toStruct, ".", builtinReplacement, " = ",
                                                     fromStruct, ".", builtinReplacement, ";");
            }
            else
            {
                conversion = BuildConcatenatedImmutableString(
                    toStruct, ".", builtinReplacement, " = ", wgslName.conversionFunc, "(",
                    fromStruct, ".", builtinReplacement, ");");
            }
            ioblock->angleConversionFuncs.push_back(conversion);
        }

        return true;
    }

    // Declares one fragment output per element of gl_FragData.
    static void GenerateForFragData(RewritePipelineVarOutput::WgslIOBlock *ioblock,
                                    RewritePipelineVarOutput::RewrittenVarSet *varsToReplace,
                                    ImmutableString toStruct,
                                    ImmutableString fromStruct,
                                    TCompiler &compiler)
    {
        const TVariable *fragData = compiler.getSymbolTable().gl_FragData();
        varsToReplace->insert(fragData->uniqueId().get());

        ImmutableString replacement = CreateNameToReplaceBuiltin(ImmutableString("gl_FragData"));

        // E.g. `gl_FragData_ : array<vec4<f32>, 1>,`.
        TStringStream typeStream;
        WriteWgslType(typeStream, fragData->getType(), {});
        TString type = typeStream.str();
        ioblock->angleGlobalMembers.push_back(
            BuildConcatenatedImmutableString(replacement, " : ", type.c_str(), ","));

        for (unsigned int i = 0; i < fragData->getType().getOutermostArraySize(); i++)
        {
            ImmutableString element = BuildConcatenatedImmutableString(replacement, i);

            // E.g. `@location(0) gl_FragData_0 : vec4<f32>,`.
            ioblock->angleAnnotatedMembers.push_back(
                BuildConcatenatedImmutableString("@location(", i, ") ", element, " : vec4<f32>,"));

            // E.g. `ANGLE_output_annotated.gl_FragData_0 = ANGLE_output_global.gl_FragData_[0];`.
            ioblock->angleConversionFuncs.push_back(BuildConcatenatedImmutableString(
                toStruct, ".", element, " = ", fromStruct, ".", replacement, "[", i, "];"));
        }
    }

    // gl_SampleMaskIn and gl_SampleMask of OES_sample_variables are arrays of
    // ceil(gl_MaxSamples / 32) elements, which is 1 element since WebGPU has at most 4 samples. The
    // shader reads and writes the array in the global struct, and the WGSL main function copies
    // its element from or to the sample_mask built-in of the annotated struct, reinterpreting the
    // bits. E.g. for gl_SampleMask:
    //
    // struct ANGLE_Output_Global {
    //   gl_SampleMask_ : array<i32, 1>,
    // };
    // struct ANGLE_Output_Annotated {
    //   @builtin(sample_mask) gl_SampleMask_ : u32,
    // };
    // ...
    //   ANGLE_output_annotated.gl_SampleMask_ =
    //   bitcast<u32>(ANGLE_output_global.gl_SampleMask_[0]);
    //
    // WebGPU ANDs the sample_mask output with the coverage of the fragment and the sample mask of
    // the pipeline, and ignores the bits of the samples that the framebuffer doesn't have.
    static bool GenerateForSampleMask(RewritePipelineVarOutput::WgslIOBlock *ioblock,
                                      RewritePipelineVarOutput::RewrittenVarSet *varsToReplace,
                                      ImmutableString toStruct,
                                      ImmutableString fromStruct,
                                      TCompiler &compiler,
                                      IOType ioType,
                                      const std::string &shaderVarName)
    {
        ASSERT(compiler.getShaderType() == GL_FRAGMENT_SHADER);
        const TVariable *sampleMask =
            static_cast<const TVariable *>(compiler.getSymbolTable().findBuiltIn(
                ImmutableString(shaderVarName.c_str()), compiler.getShaderVersion()));
        ASSERT(sampleMask);
        const TType &sampleMaskType = sampleMask->getType();
        ASSERT(sampleMaskType.isArray() && !sampleMaskType.isArrayOfArrays());
        if (sampleMaskType.getOutermostArraySize() != 1)
        {
            ANGLE_LOG(ERR) << shaderVarName << " must have one element";
            return false;
        }
        varsToReplace->insert(sampleMask->uniqueId().get());

        ImmutableString builtinReplacement = CreateNameToReplaceBuiltin(sampleMask->name());

        // E.g. `gl_SampleMask_ : array<i32, 1>,`.
        TStringStream arrayTypeStream;
        WriteWgslType(arrayTypeStream, sampleMaskType, {});
        ioblock->angleGlobalMembers.push_back(BuildConcatenatedImmutableString(
            builtinReplacement, " : ", arrayTypeStream.str().c_str(), ","));

        // E.g. `@builtin(sample_mask) gl_SampleMask_ : u32,`.
        ioblock->angleAnnotatedMembers.push_back(BuildConcatenatedImmutableString(
            "@builtin(sample_mask) ", builtinReplacement, " : u32,"));

        if (ioType == IOType::Input)
        {
            // E.g. `ANGLE_input_global.gl_SampleMaskIn_[0] =
            // bitcast<i32>(ANGLE_input_annotated.gl_SampleMaskIn_);`.
            ioblock->angleConversionFuncs.push_back(BuildConcatenatedImmutableString(
                toStruct, ".", builtinReplacement, "[0] = bitcast<i32>(", fromStruct, ".",
                builtinReplacement, ");"));
        }
        else
        {
            // E.g. `ANGLE_output_annotated.gl_SampleMask_ =
            // bitcast<u32>(ANGLE_output_global.gl_SampleMask_[0]);`.
            ioblock->angleConversionFuncs.push_back(BuildConcatenatedImmutableString(
                toStruct, ".", builtinReplacement, " = bitcast<u32>(", fromStruct, ".",
                builtinReplacement, "[0]);"));
        }

        return true;
    }
};

// Given a list of `shaderVars` (as well as `compiler` and a list of global variables in the GLSL
// source, `globalVars`), computes the fields that should appear in the input/output pipeline
// structs and the annotations that should appear in the WGSL source.
//
// `ioblock` will be filled with strings that make up the resulting structs, and with the strings
// indicated by `fromStruct` and `toStruct`. `varsToReplace` will be filled with the symbols that
// should be replaced in the final WGSL source wtih struct accesses.
//
// Finally, `debugString` should describe `shaderVars` (e.g. "input varyings"), and `ioType`
// indicates whether `shaderVars` is meant to be an input or output variable, which is useful for
// debugging asserts.
[[nodiscard]] bool RewritePipelineVarOutputBuilder::GeneratePipelineStructStrings(
    RewritePipelineVarOutput::WgslIOBlock *ioblock,
    RewritePipelineVarOutput::RewrittenVarSet *varsToReplace,
    ImmutableString toStruct,
    ImmutableString fromStruct,
    const std::vector<ShaderVariable> &shaderVars,
    const GlobalVars &globalVars,
    TCompiler &compiler,
    IOType ioType,
    const std::string &debugString)
{
    for (const ShaderVariable &shaderVar : shaderVars)
    {
        if (shaderVar.name == "gl_FragData")
        {
            GenerateForFragData(ioblock, varsToReplace, toStruct, fromStruct, compiler);
            continue;
        }

        if (shaderVar.name == "gl_SecondaryFragColorEXT" ||
            shaderVar.name == "gl_SecondaryFragDataEXT")
        {
            // TODO(anglebug.com/42267100): declare these as multiple variables.
            UNIMPLEMENTED();
            return false;
        }

        if (shaderVar.name == "gl_SampleMaskIn" || shaderVar.name == "gl_SampleMask")
        {
            ASSERT(ioType ==
                   (shaderVar.name == "gl_SampleMaskIn" ? IOType::Input : IOType::Output));
            if (!GenerateForSampleMask(ioblock, varsToReplace, toStruct, fromStruct, compiler,
                                       ioType, shaderVar.name))
            {
                return false;
            }
            continue;
        }

        if (shaderVar.name == "gl_SamplePosition")
        {
            // TranslatorWGSL replaced gl_SamplePosition with a variable that it computes from
            // gl_SampleID, which GenerateMainFunctionAndIOStructs() adds to the inputs.
            ASSERT(ioType == IOType::Input);
            continue;
        }

        if (kOutputVariableUses)
        {
            std::cout << "Use of " << (shaderVar.isBuiltIn() ? "builtin " : "") << debugString
                      << ": " << shaderVar.name << std::endl;
        }

        if (shaderVar.isBuiltIn())
        {
            if (!GenerateForBuiltinVar(ioblock, varsToReplace, toStruct, fromStruct, compiler,
                                       ioType, shaderVar.name))
            {
                return false;
            }
        }
        else
        {
            if (!shaderVar.active)
            {
                // Skip any inactive attributes as they won't be assigned a location anyway.
                continue;
            }

            auto globalVarIt = globalVars.find(shaderVar.name);
            if (globalVarIt == globalVars.end())
            {
                ANGLE_LOG(ERR) << "Should have found " << shaderVar.name << " in global vars";
                return false;
            }
            TIntermDeclaration *declNode = globalVarIt->second;
            const TVariable *astVar      = &ViewDeclaration(*declNode).symbol.variable();

            if (astVar->getType().getStruct())
            {
                // TODO(anglebug.com/42267100): need to support structs, which WGSL does not allow
                // in the input and output structs of an entry point.
                ANGLE_LOG(ERR) << "Shader in/out variables of struct type currently not supported.";
                return false;
            }

            TStringStream userVarNameStream;
            WriteNameOf(userVarNameStream, *astVar, kUserVariableNamePrefix);
            TString userVarNameStr = userVarNameStream.str();

            varsToReplace->insert(astVar->uniqueId().get());

            // E.g. `_uuserVar : i32,`.
            TStringStream typeStream;
            WriteWgslType(typeStream, astVar->getType(), {});
            TString type = typeStream.str();
            ImmutableString globalStructVar =
                BuildConcatenatedImmutableString(userVarNameStr.c_str(), " : ", type.c_str(), ",");
            ioblock->angleGlobalMembers.push_back(globalStructVar);

            if (astVar->getType().isArray())
            {
                // TODO(anglebug.com/42267100): need to support arrays (of scalars, vectors, and
                // matrices, maybe structs).
                ANGLE_LOG(ERR) << "Shader in/out variables of array type currently not supported.";
                return false;
            }
            else if (astVar->getType().isMatrix())
            {
                // E.g.
                // @location(@@@@@@) outMatArr_col0 : vec3<f32>,
                // @location(@@@@@@) outMatArr_col1 : vec3<f32>,
                // @location(@@@@@@) outMatArr_col2 : vec3<f32>,

                TStringStream colVarList;

                // To the input/output struct, add one vector variable per matrix column.
                uint8_t cols = astVar->getType().getCols();
                for (uint8_t i = 0; i < cols; i++)
                {
                    const char *locationAnnotationStr = "@location(@@@@@@) ";

                    TStringStream rowVecTypeStream;
                    TType rowVecAstType = astVar->getType();
                    rowVecAstType.toMatrixColumnType();
                    WriteWgslType(rowVecTypeStream, rowVecAstType, {});
                    TString rowVecType = rowVecTypeStream.str();

                    ImmutableString colVarName =
                        BuildConcatenatedImmutableString(userVarNameStr.c_str(), "_col", i);

                    if (ioType == IOType::Input)
                    {
                        colVarList << fromStruct << "." << colVarName;
                        if (i != cols - 1)
                        {
                            colVarList << ", ";
                        }
                    }

                    // Add a column vec to the WGSL in/out block.
                    ImmutableString annotatedStructVar = BuildConcatenatedImmutableString(
                        locationAnnotationStr, colVarName, " : ", rowVecType.c_str(), ",");
                    ioblock->angleAnnotatedMembers.push_back(annotatedStructVar);

                    // When outputting matrices, they need to be split into column vectors which are
                    // then placed in the WGSL in/out block.
                    if (ioType == IOType::Output)
                    {
                        // e.g.
                        // ANGLE_output_annotated.outMatArr_col0 = ANGLE_output_global.outMatArr[0];
                        // ANGLE_output_annotated.outMatArr_col1 = ANGLE_output_global.outMatArr[1];
                        // ANGLE_output_annotated.outMatArr_col2 = ANGLE_output_global.outMatArr[2];
                        ImmutableString extractColVec = BuildConcatenatedImmutableString(
                            toStruct, '.', colVarName, " = ", fromStruct, '.',
                            userVarNameStr.c_str(), '[', i, "];");
                        ioblock->angleConversionFuncs.push_back(extractColVec);
                    }
                }

                // If input, construct the global matrix var from the column vectors in the WGSL
                // input block.
                if (ioType == IOType::Input)
                {
                    // e.g. ANGLE_input_global.inMat = mat3x3<f32>(ANGLE_input_annotated.inMat_col0,
                    // ANGLE_input_annotated.inMat_col1, ANGLE_input_annotated.inMat_col2);
                    ImmutableString conversion = BuildConcatenatedImmutableString(
                        toStruct, ".", userVarNameStr.c_str(), " = ", type.c_str(), '(',
                        colVarList.str().c_str(), ");");
                    ioblock->angleConversionFuncs.push_back(conversion);
                }
            }
            else
            {
                // The only two types supported natively by WGSL are scalars and vectors.
                ASSERT((astVar->getType().isVector() || astVar->getType().isScalar()) &&
                       !astVar->getType().isArray());

                // E.g. `@location(@@@@@@) _uuserVar : i32,`.
                const char *locationAnnotationStr = "@location(@@@@@@) ";
                ImmutableString annotatedStructVar =
                    BuildConcatenatedImmutableString(locationAnnotationStr, globalStructVar);
                ioblock->angleAnnotatedMembers.push_back(annotatedStructVar);

                // E.g. `ANGLE_input_global._uuserVar = ANGLE_input_annotated._uuserVar;`
                ImmutableString conversion =
                    BuildConcatenatedImmutableString(toStruct, ".", userVarNameStr.c_str(), " = ",
                                                     fromStruct, ".", userVarNameStr.c_str(), ";");
                ioblock->angleConversionFuncs.push_back(conversion);
            }
        }
    }

    return true;
}

bool RewritePipelineVarOutputBuilder::GenerateMainFunctionAndIOStructs(
    TCompiler &compiler,
    TIntermBlock &root,
    RewritePipelineVarOutput &outVarReplacements)
{
    GlobalVars globalVars = FindGlobalVars(&root);

    // The Dawn WGSL compiler generates an error if there is no builtin(position) variable in a
    // vertex shader, though it doesn't look like the WGSL spec requires this. GLSL doesn't require
    // use of gl_Position (only that its value is undefined if not written to). So, generate a
    // @builtin(position) variable by pretending gl_Position is present even if it's not.
    if (compiler.getShaderType() == GL_VERTEX_SHADER)
    {
        bool hasPosition = false;
        for (const ShaderVariable &shaderVar : compiler.getOutputVaryings())
        {
            if (shaderVar.name == std::string("gl_Position"))
            {
                hasPosition = true;
            }
        }

        if (!hasPosition)
        {
            if (!GenerateForBuiltinVar(
                    &outVarReplacements.mOutputBlock, &outVarReplacements.mAngleOutputVars,
                    /*toStruct=*/ImmutableString(kBuiltinOutputAnnotatedStructName),
                    /*fromStruct=*/ImmutableString(kBuiltinOutputStructName), compiler,
                    IOType::Output, "gl_Position"))
            {
                return false;
            }
        }
    }

    // TranslatorWGSL computes gl_SamplePosition from gl_SampleID, so the shader needs the
    // sample_index input even if it doesn't use gl_SampleID itself.
    if (compiler.getShaderType() == GL_FRAGMENT_SHADER)
    {
        bool hasSampleID       = false;
        bool hasSamplePosition = false;
        for (const ShaderVariable &shaderVar : compiler.getInputVaryings())
        {
            hasSampleID       = hasSampleID || shaderVar.name == "gl_SampleID";
            hasSamplePosition = hasSamplePosition || shaderVar.name == "gl_SamplePosition";
        }

        if (hasSamplePosition && !hasSampleID)
        {
            if (!GenerateForBuiltinVar(
                    &outVarReplacements.mInputBlock, &outVarReplacements.mAngleInputVars,
                    /*toStruct=*/ImmutableString(kBuiltinInputStructName),
                    /*fromStruct=*/ImmutableString(kBuiltinInputAnnotatedStructName), compiler,
                    IOType::Input, "gl_SampleID"))
            {
                return false;
            }
        }
    }

    if (!RewritePipelineVarOutputBuilder::GeneratePipelineStructStrings(
            &outVarReplacements.mInputBlock, &outVarReplacements.mAngleInputVars,
            /*toStruct=*/ImmutableString(kBuiltinInputStructName),
            /*fromStruct=*/ImmutableString(kBuiltinInputAnnotatedStructName),
            compiler.getInputVaryings(), globalVars, compiler, IOType::Input, "input varyings") ||
        !RewritePipelineVarOutputBuilder::GeneratePipelineStructStrings(
            &outVarReplacements.mInputBlock, &outVarReplacements.mAngleInputVars,
            /*toStruct=*/ImmutableString(kBuiltinInputStructName),
            /*fromStruct=*/ImmutableString(kBuiltinInputAnnotatedStructName),
            compiler.getAttributes(), globalVars, compiler, IOType::Input, "input attributes") ||
        !RewritePipelineVarOutputBuilder::GeneratePipelineStructStrings(
            &outVarReplacements.mOutputBlock, &outVarReplacements.mAngleOutputVars,
            /*toStruct=*/ImmutableString(kBuiltinOutputAnnotatedStructName),
            /*fromStruct=*/ImmutableString(kBuiltinOutputStructName), compiler.getOutputVaryings(),
            globalVars, compiler, IOType::Output, "output varyings") ||
        !RewritePipelineVarOutputBuilder::GeneratePipelineStructStrings(
            &outVarReplacements.mOutputBlock, &outVarReplacements.mAngleOutputVars,
            /*toStruct=*/ImmutableString(kBuiltinOutputAnnotatedStructName),
            /*fromStruct=*/ImmutableString(kBuiltinOutputStructName), compiler.getOutputVariables(),
            globalVars, compiler, IOType::Output, "output variables"))
    {
        return false;
    }

    return true;
}

RewritePipelineVarOutput::RewritePipelineVarOutput(sh::GLenum shaderType) : mShaderType(shaderType)
{}

bool RewritePipelineVarOutput::IsInputVar(TSymbolUniqueId angleInputVar) const
{
    return mAngleInputVars.count(angleInputVar.get()) > 0;
}
bool RewritePipelineVarOutput::IsOutputVar(TSymbolUniqueId angleOutputVar) const
{
    return mAngleOutputVars.count(angleOutputVar.get()) > 0;
}

// static
bool RewritePipelineVarOutput::OutputIOStruct(TInfoSinkBase &output,
                                              WgslIOBlock &block,
                                              ImmutableString builtinStructType,
                                              ImmutableString builtinStructName,
                                              ImmutableString builtinAnnotatedStructType)
{

    if (!block.angleGlobalMembers.empty())
    {
        // Output global struct definition.
        output << "struct " << builtinStructType << " {\n";
        for (const ImmutableString &globalMember : block.angleGlobalMembers)
        {
            output << "  " << globalMember << "\n";
        }
        output << "};\n\n";
        // Output decl of global struct.
        output << "var<private> " << builtinStructName << " : " << builtinStructType << ";\n\n";
        // Output annotated struct definition.
        output << "struct " << builtinAnnotatedStructType << " {\n";
        for (const ImmutableString &annotatedMember : block.angleAnnotatedMembers)
        {
            output << "  " << annotatedMember << "\n";
        }
        output << "};\n\n";
    }

    return true;
}

bool RewritePipelineVarOutput::OutputStructs(TInfoSinkBase &output)
{
    if (!OutputIOStruct(output, mInputBlock, ImmutableString(kBuiltinInputStructType),
                        ImmutableString(kBuiltinInputStructName),
                        ImmutableString(kBuiltinInputAnnotatedStructType)) ||
        !OutputIOStruct(output, mOutputBlock, ImmutableString(kBuiltinOutputStructType),
                        ImmutableString(kBuiltinOutputStructName),
                        ImmutableString(kBuiltinOutputAnnotatedStructType)))
    {
        return false;
    }

    return true;
}

// Could split OutputMainFunction() into the different parts of the main function.
bool RewritePipelineVarOutput::OutputMainFunction(TInfoSinkBase &output)
{
    if (mShaderType == GL_VERTEX_SHADER)
    {
        output << "@vertex\n";
    }
    else
    {
        ASSERT(mShaderType == GL_FRAGMENT_SHADER);
        output << "@fragment\n";
    }
    output << "fn wgslMain(";
    if (!mInputBlock.angleGlobalMembers.empty())
    {
        output << kBuiltinInputAnnotatedStructName << " : " << kBuiltinInputAnnotatedStructType;
    }
    output << ")";
    if (!mOutputBlock.angleGlobalMembers.empty())
    {
        output << " -> " << kBuiltinOutputAnnotatedStructType;
    }
    output << "\n{\n";
    for (const ImmutableString &conversionFunc : mInputBlock.angleConversionFuncs)
    {
        output << "  " << conversionFunc << "\n";
    }
    output << "  " << '_' << kUserVariableNamePrefix << "main()" << ";\n";

    if (!mOutputBlock.angleGlobalMembers.empty())
    {
        output << "  var " << kBuiltinOutputAnnotatedStructName << " : "
               << kBuiltinOutputAnnotatedStructType << ";\n";
        for (const ImmutableString &conversionFunc : mOutputBlock.angleConversionFuncs)
        {
            output << "  " << conversionFunc << "\n";
        }
        output << "  return " << kBuiltinOutputAnnotatedStructName << ";\n";
    }
    output << "}\n";
    return true;
}

bool GenerateMainFunctionAndIOStructs(TCompiler &compiler,
                                      TIntermBlock &root,
                                      RewritePipelineVarOutput &outVarReplacements)
{
    return RewritePipelineVarOutputBuilder::GenerateMainFunctionAndIOStructs(compiler, root,
                                                                             outVarReplacements);
}
}  // namespace sh
