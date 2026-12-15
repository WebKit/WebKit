//
// Copyright 2026 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#include "gtest/gtest.h"

#include "common/CompiledShaderState.h"
#include "libANGLE/Program.h"
#include "libANGLE/ProgramExecutable.h"
#include "libANGLE/renderer/gl/FunctionsGL.h"
#include "libANGLE/renderer/gl/renderergl_utils.h"
#include "platform/autogen/FeaturesGL_autogen.h"

#include <array>
#include <limits>
#include <string>
#include <vector>

namespace rx
{
namespace
{

struct StubGLStrings
{
    const char *vendor   = "";
    const char *renderer = "";
    const char *version  = "";
};

const StubGLStrings *gStubGLStrings = nullptr;

class ScopedStubGLStrings : angle::NonCopyable
{
  public:
    explicit ScopedStubGLStrings(const StubGLStrings &strings) : mPrevStrings(gStubGLStrings)
    {
        gStubGLStrings = &strings;
    }
    ~ScopedStubGLStrings() { gStubGLStrings = mPrevStrings; }

  private:
    const StubGLStrings *mPrevStrings = nullptr;
};

const GLubyte *GL_APIENTRY StubGetString(GLenum name)
{
    if (gStubGLStrings == nullptr)
    {
        return reinterpret_cast<const GLubyte *>("");
    }
    switch (name)
    {
        case GL_VENDOR:
            return reinterpret_cast<const GLubyte *>(gStubGLStrings->vendor);
        case GL_RENDERER:
            return reinterpret_cast<const GLubyte *>(gStubGLStrings->renderer);
        case GL_VERSION:
            return reinterpret_cast<const GLubyte *>(gStubGLStrings->version);
        default:
            return reinterpret_cast<const GLubyte *>("");
    }
}

class StubFunctionsGL : public FunctionsGL
{
  public:
    StubFunctionsGL()
    {
        standard  = STANDARD_GL_ES;
        version   = gl::Version(3, 0);
        profile   = 0;
        getString = StubGetString;
    }

  private:
    void *loadProcAddress(const std::string &) const override { return nullptr; }
};

sh::ShaderVariable MakeShaderVar(GLenum type, const std::string &name, bool staticUse = true)
{
    sh::ShaderVariable var(type);
    var.name       = name;
    var.mappedName = name;
    var.staticUse  = staticUse;
    var.active     = staticUse;
    return var;
}

gl::CompiledShaderState MakeVertexShaderState()
{
    gl::CompiledShaderState state(gl::ShaderType::Vertex);
    state.shaderVersion = 300;
    return state;
}

// Test parsing of PowerVR driver version strings.
TEST(RendererGLUtilsTest, GetPowerVRDriverVersion)
{
    std::array<int, 2> version = {0, 0};

    // Valid PowerVR driver version strings
    EXPECT_TRUE(GetPowerVRDriverVersion("Imagination Technologies", "PowerVR D-Series DXT-48-1536",
                                        "OpenGL ES 3.2 build 25.3@6908880", &version));
    EXPECT_EQ(version[0], 25);
    EXPECT_EQ(version[1], 3);

    EXPECT_TRUE(GetPowerVRDriverVersion("Imagination Technologies", "PowerVR D-Series DXT-48-1536",
                                        "OpenGL ES 3.2 build 26.1@7000000", &version));
    EXPECT_EQ(version[0], 26);
    EXPECT_EQ(version[1], 1);

    // Negative tests
    EXPECT_FALSE(GetPowerVRDriverVersion("", "", "", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("", "PowerVR D-Series DXT-48-1536",
                                         "OpenGL ES 3.2 build 25.3@6908880", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("Imagination Technologies", "",
                                         "OpenGL ES 3.2 build 25.3@6908880", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("Imagination Technologies", "Some Other Renderer",
                                         "OpenGL ES 3.2 build 25.3@6908880", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("Imagination Technologies", "PowerVR D-Series DXT-48-1536",
                                         "", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("Intel", "Mesa DRI Intel(R) HD Graphics 4000 (IVB GT2)",
                                         "OpenGL ES 3.2 build 25.3@6908880", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("Imagination Technologies", "PowerVR D-Series DXT-48-1536",
                                         "without build version", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("Imagination Technologies", "PowerVR D-Series DXT-48-1536",
                                         "build invalid@version", &version));
    EXPECT_FALSE(GetPowerVRDriverVersion("Imagination Technologies", "PowerVR D-Series DXT-48-1536",
                                         "build 26@7000000", &version));
}

// Verify PowerVR vertex output limit workarounds are enabled on PowerVR and disabled on
// non-PowerVR vendors.
TEST(RendererGLUtilsTest, LimitVertexOutputsAtLinkTimeFeatureCondition)
{
    StubFunctionsGL functions;

    {
        StubGLStrings pvrStrings{"Imagination Technologies", "PowerVR D-Series DXT-48-1536",
                                 "OpenGL ES 3.2 build 25.3@6908880"};
        ScopedStubGLStrings guard(pvrStrings);
        angle::FeaturesGL features;
        nativegl_gl::InitializeFeatures(&functions, &features);
        EXPECT_TRUE(features.limitMaxVaryingVectorsTo15.enabled);
        EXPECT_TRUE(features.limitVertexOutputsAtLinkTime.enabled);
    }

    {
        StubGLStrings qualcommStrings{"Qualcomm", "Adreno (TM) 740", "OpenGL ES 3.2"};
        ScopedStubGLStrings guard(qualcommStrings);
        angle::FeaturesGL features;
        nativegl_gl::InitializeFeatures(&functions, &features);
        EXPECT_FALSE(features.limitMaxVaryingVectorsTo15.enabled);
        EXPECT_FALSE(features.limitVertexOutputsAtLinkTime.enabled);
    }
}

// Verify scalar transform feedback boundary counts (59, 60, 63) with and without gl_Position.
TEST(RendererGLUtilsTest, CountMaxVertexOutputsScalarXFB)
{
    auto countScalars = [](size_t scalarCount, bool includeGlPosition) {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        if (includeGlPosition)
        {
            vs.outputVaryings.push_back(MakeShaderVar(GL_FLOAT_VEC4, "gl_Position"));
        }
        std::vector<gl::TransformFeedbackVarying> tfVaryings;
        tfVaryings.reserve(scalarCount);
        for (size_t i = 0; i < scalarCount; ++i)
        {
            sh::ShaderVariable v = MakeShaderVar(GL_FLOAT, "v" + std::to_string(i));
            vs.outputVaryings.push_back(v);
            tfVaryings.emplace_back(v, GL_INVALID_INDEX);
        }

        size_t outputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false, gl::ShaderType::Vertex,
                                          tfVaryings, &outputs));
        return outputs;
    };

    EXPECT_EQ(60u, countScalars(59, true));
    EXPECT_EQ(61u, countScalars(60, true));
    EXPECT_EQ(64u, countScalars(63, true));
    // gl_Position is always counted because ShaderGL::compile sets initGLPosition = true.
    EXPECT_EQ(61u, countScalars(60, false));
}

// Verify pure vertex -> fragment varying accounting without transform feedback, including active vs
// inactive scalars and conservative partial-component split bounds on vector varyings.
TEST(RendererGLUtilsTest, CountMaxVertexOutputsFragmentVaryings)
{
    auto countPureFS = [](GLenum type, size_t count, bool fsStaticUse) {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        std::vector<sh::ShaderVariable> fsInputs;
        vs.outputVaryings.reserve(count);
        fsInputs.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            const std::string name = "v" + std::to_string(i);
            vs.outputVaryings.push_back(MakeShaderVar(type, name));
            fsInputs.push_back(MakeShaderVar(type, name, fsStaticUse));
        }
        std::vector<gl::ProgramVaryingRef> merged;
        merged.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            merged.push_back({&vs.outputVaryings[i], &fsInputs[i], gl::ShaderType::Vertex,
                              gl::ShaderType::Fragment});
        }
        size_t outputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, merged, /*isSeparable=*/false,
                                          gl::ShaderType::InvalidEnum, {}, &outputs));
        return outputs;
    };

    // Pure VS -> FS scalars: 59 active -> 60, 60 active -> 61, 60 inactive -> 1 (gl_Position).
    EXPECT_EQ(60u, countPureFS(GL_FLOAT, 59, true));
    EXPECT_EQ(61u, countPureFS(GL_FLOAT, 60, true));
    EXPECT_EQ(1u, countPureFS(GL_FLOAT, 60, false));

    // Vector varyings in FS conservatively allow partial-component splits: vec2 -> 1, vec3 -> 2,
    // vec4 -> 2 outputs per vector.
    EXPECT_EQ(17u, countPureFS(GL_FLOAT_VEC2, 16, true));
    EXPECT_EQ(31u, countPureFS(GL_FLOAT_VEC3, 15, true));
    EXPECT_EQ(33u, countPureFS(GL_FLOAT_VEC4, 16, true));
}

// Verify separable vertex-only program outputs (where ref.backShader == nullptr) are counted when
// isSeparable is true and ignored when isSeparable is false.
TEST(RendererGLUtilsTest, CountMaxVertexOutputsSeparableVertexOnly)
{
    auto countUnmatchedVS = [](GLenum type, size_t count, bool isSeparable, bool withXFB) {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        std::vector<gl::TransformFeedbackVarying> tfVaryings;
        vs.outputVaryings.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            sh::ShaderVariable v = MakeShaderVar(type, "v" + std::to_string(i));
            vs.outputVaryings.push_back(v);
            if (withXFB)
            {
                tfVaryings.emplace_back(v, GL_INVALID_INDEX);
            }
        }
        std::vector<gl::ProgramVaryingRef> merged;
        merged.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            merged.push_back({&vs.outputVaryings[i], nullptr, gl::ShaderType::Vertex,
                              gl::ShaderType::InvalidEnum});
        }
        size_t outputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(
            vs, merged, isSeparable, withXFB ? gl::ShaderType::Vertex : gl::ShaderType::InvalidEnum,
            tfVaryings, &outputs));
        return outputs;
    };

    // Separable vertex-only outputs are counted conservatively (with component split bounds).
    EXPECT_EQ(60u, countUnmatchedVS(GL_FLOAT, 59, /*isSeparable=*/true, /*withXFB=*/false));
    EXPECT_EQ(61u, countUnmatchedVS(GL_FLOAT, 60, /*isSeparable=*/true, /*withXFB=*/false));
    EXPECT_EQ(33u, countUnmatchedVS(GL_FLOAT_VEC4, 16, /*isSeparable=*/true, /*withXFB=*/false));
    // Separable vertex-only outputs also captured by XFB count both consumers: 1 + 30 + 30 = 61.
    EXPECT_EQ(61u, countUnmatchedVS(GL_FLOAT, 30, /*isSeparable=*/true, /*withXFB=*/true));
    // Non-separable unmatched vertex outputs without XFB are not consumed: 1 (gl_Position only).
    EXPECT_EQ(1u, countUnmatchedVS(GL_FLOAT, 60, /*isSeparable=*/false, /*withXFB=*/false));
}

// Verify vector transform feedback and dual FS+XFB vector/mixed accounting.
TEST(RendererGLUtilsTest, CountMaxVertexOutputsVectorAndDualXFB)
{
    // 16 vec4 outputs: 16 XFB outputs (17 total); 16 * 2 FS split + 16 XFB = 49 total.
    {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        std::vector<sh::ShaderVariable> fsInputs;
        std::vector<gl::TransformFeedbackVarying> tfVaryings;
        for (int i = 0; i < 16; ++i)
        {
            sh::ShaderVariable v = MakeShaderVar(GL_FLOAT_VEC4, "v" + std::to_string(i));
            vs.outputVaryings.push_back(v);
            fsInputs.push_back(v);
            tfVaryings.emplace_back(v, GL_INVALID_INDEX);
        }
        std::vector<gl::ProgramVaryingRef> merged;
        for (size_t i = 0; i < fsInputs.size(); ++i)
        {
            merged.push_back({&vs.outputVaryings[i], &fsInputs[i], gl::ShaderType::Vertex,
                              gl::ShaderType::Fragment});
        }

        size_t xfbOnlyOutputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false, gl::ShaderType::Vertex,
                                          tfVaryings, &xfbOnlyOutputs));
        EXPECT_EQ(17u, xfbOnlyOutputs);

        size_t dualOutputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, merged, /*isSeparable=*/false, gl::ShaderType::Vertex,
                                          tfVaryings, &dualOutputs));
        EXPECT_EQ(49u, dualOutputs);
    }

    // 15 vec3 + 15 float in both FS and XFB: 1 + (15*2 + 15) + (15 + 15) = 76.
    {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        std::vector<sh::ShaderVariable> fsInputs;
        std::vector<gl::TransformFeedbackVarying> tfVaryings;
        for (int i = 0; i < 15; ++i)
        {
            sh::ShaderVariable v3 = MakeShaderVar(GL_FLOAT_VEC3, "v3_" + std::to_string(i));
            sh::ShaderVariable v1 = MakeShaderVar(GL_FLOAT, "v1_" + std::to_string(i));
            vs.outputVaryings.push_back(v3);
            vs.outputVaryings.push_back(v1);
            fsInputs.push_back(v3);
            fsInputs.push_back(v1);
            tfVaryings.emplace_back(v3, GL_INVALID_INDEX);
            tfVaryings.emplace_back(v1, GL_INVALID_INDEX);
        }
        std::vector<gl::ProgramVaryingRef> merged;
        for (size_t i = 0; i < fsInputs.size(); ++i)
        {
            merged.push_back({&vs.outputVaryings[i], &fsInputs[i], gl::ShaderType::Vertex,
                              gl::ShaderType::Fragment});
        }

        size_t outputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, merged, /*isSeparable=*/false, gl::ShaderType::Vertex,
                                          tfVaryings, &outputs));
        EXPECT_EQ(76u, outputs);
    }
}

// Verify dual FS+XFB scalar accounting when the same scalar outputs are consumed by the fragment
// shader and captured by transform feedback.
TEST(RendererGLUtilsTest, CountMaxVertexOutputsDualScalarXFB)
{
    auto countDualScalars = [](size_t count) {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        std::vector<sh::ShaderVariable> fsInputs;
        std::vector<gl::TransformFeedbackVarying> tfVaryings;
        for (size_t i = 0; i < count; ++i)
        {
            sh::ShaderVariable v = MakeShaderVar(GL_FLOAT, "v" + std::to_string(i));
            vs.outputVaryings.push_back(v);
            fsInputs.push_back(v);
            tfVaryings.emplace_back(v, GL_INVALID_INDEX);
        }
        std::vector<gl::ProgramVaryingRef> merged;
        for (size_t i = 0; i < count; ++i)
        {
            merged.push_back({&vs.outputVaryings[i], &fsInputs[i], gl::ShaderType::Vertex,
                              gl::ShaderType::Fragment});
        }
        size_t outputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, merged, /*isSeparable=*/false, gl::ShaderType::Vertex,
                                          tfVaryings, &outputs));
        return outputs;
    };

    EXPECT_EQ(59u, countDualScalars(29));
    EXPECT_EQ(61u, countDualScalars(30));
}

// Verify ES 3.0 matrices, arrays (whole vs indexed element), and struct varyings.
TEST(RendererGLUtilsTest, CountMaxVertexOutputsMatricesArraysAndStructs)
{
    gl::CompiledShaderState vs = MakeVertexShaderState();

    // Non-square matrices: mat2x4 (2 cols of vec4) and mat4x2 (4 cols of vec2).
    sh::ShaderVariable mat2x4Var = MakeShaderVar(GL_FLOAT_MAT2x4, "m24");
    sh::ShaderVariable mat4x2Var = MakeShaderVar(GL_FLOAT_MAT4x2, "m42");
    // Array of 5 floats: whole array = 5 outputs, single element = 1 output.
    sh::ShaderVariable arrVar = MakeShaderVar(GL_FLOAT, "arr");
    arrVar.arraySizes         = {5};
    // Struct with vec3 and mat2 fields: FS split gives (2 + 2) = 4 outputs.
    sh::ShaderVariable structVar(GL_NONE);
    structVar.name              = "s";
    structVar.mappedName        = "s";
    structVar.structOrBlockName = "S";
    structVar.staticUse         = true;
    structVar.fields.push_back(MakeShaderVar(GL_FLOAT_VEC3, "a"));
    structVar.fields.push_back(MakeShaderVar(GL_FLOAT_MAT2, "b"));

    vs.outputVaryings                        = {mat2x4Var, mat4x2Var, arrVar, structVar};
    std::vector<sh::ShaderVariable> fsInputs = vs.outputVaryings;
    std::vector<gl::ProgramVaryingRef> merged;
    for (size_t i = 0; i < fsInputs.size(); ++i)
    {
        merged.push_back({&vs.outputVaryings[i], &fsInputs[i], gl::ShaderType::Vertex,
                          gl::ShaderType::Fragment});
    }

    // FS only: 1 (gl_Position) + 4 (mat2x4: 2*2) + 4 (mat4x2: 4*1) + 5 (arr) + 4 (struct) = 18.
    size_t fsOutputs = 0;
    EXPECT_TRUE(CountMaxVertexOutputs(vs, merged, /*isSeparable=*/false,
                                      gl::ShaderType::InvalidEnum, {}, &fsOutputs));
    EXPECT_EQ(18u, fsOutputs);

    // XFB whole array vs single element vs matrix vs struct field.
    std::vector<gl::TransformFeedbackVarying> tfWhole = {
        gl::TransformFeedbackVarying(mat2x4Var, GL_INVALID_INDEX),
        gl::TransformFeedbackVarying(mat4x2Var, GL_INVALID_INDEX),
        gl::TransformFeedbackVarying(arrVar, GL_INVALID_INDEX),
        gl::TransformFeedbackVarying(structVar.fields[1], structVar),
    };
    // 1 + 2 (mat2x4) + 4 (mat4x2) + 5 (arr) + 2 (s.b mat2) = 14.
    size_t tfWholeOutputs = 0;
    EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false, gl::ShaderType::Vertex,
                                      tfWhole, &tfWholeOutputs));
    EXPECT_EQ(14u, tfWholeOutputs);

    std::vector<gl::TransformFeedbackVarying> tfElem = {
        gl::TransformFeedbackVarying(arrVar, 2u),
    };
    // 1 + 1 (arr[2]) = 2.
    size_t tfElemOutputs = 0;
    EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false, gl::ShaderType::Vertex, tfElem,
                                      &tfElemOutputs));
    EXPECT_EQ(2u, tfElemOutputs);

    // Non-vertex linkedTransformFeedbackStage ignores tfVaryings for the vertex shader.
    size_t nonVertexTfOutputs = 0;
    EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false, gl::ShaderType::Geometry,
                                      tfWhole, &nonVertexTfOutputs));
    EXPECT_EQ(1u, nonVertexTfOutputs);
}

// Verify built-in outputs (gl_PointSize, gl_ClipDistance, gl_CullDistance, multiview) and overflow.
TEST(RendererGLUtilsTest, CountMaxVertexOutputsBuiltInsAndOverflow)
{
    // Active gl_PointSize adds 1; inactive gl_PointSize adds 0.
    {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        vs.outputVaryings.push_back(MakeShaderVar(GL_FLOAT, "gl_PointSize", false));
        size_t outputs = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false,
                                          gl::ShaderType::InvalidEnum, {}, &outputs));
        EXPECT_EQ(1u, outputs);

        vs.outputVaryings[0].staticUse = true;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false,
                                          gl::ShaderType::InvalidEnum, {}, &outputs));
        EXPECT_EQ(2u, outputs);
    }

    // Clip/cull distance adds their element counts plus 1 implicit gl_PointSize when not already
    // counted.
    {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        vs.clipDistanceSize        = 4;
        vs.cullDistanceSize        = 2;
        size_t outputs             = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false,
                                          gl::ShaderType::InvalidEnum, {}, &outputs));
        // 1 (gl_Position) + 4 (clip) + 2 (cull) + 1 (implicit gl_PointSize) = 8.
        EXPECT_EQ(8u, outputs);

        // Explicitly counting gl_PointSize does not double-count it.
        vs.outputVaryings.push_back(MakeShaderVar(GL_FLOAT, "gl_PointSize", true));
        EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false,
                                          gl::ShaderType::InvalidEnum, {}, &outputs));
        EXPECT_EQ(8u, outputs);
    }

    // Multiview (OVR_multiview2) adds 2 outputs when gl_Layer is not already counted.
    {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        vs.numViews                = 2;
        size_t outputs             = 0;
        EXPECT_TRUE(CountMaxVertexOutputs(vs, {}, /*isSeparable=*/false,
                                          gl::ShaderType::InvalidEnum, {}, &outputs));
        EXPECT_EQ(3u, outputs);
    }

    // Arithmetic overflow in array element product returns false and zeroes outVertexOutputCount.
    {
        gl::CompiledShaderState vs = MakeVertexShaderState();
        sh::ShaderVariable hugeVar = MakeShaderVar(GL_FLOAT_VEC4, "huge");
        hugeVar.arraySizes         = {std::numeric_limits<unsigned int>::max(),
                                      std::numeric_limits<unsigned int>::max(),
                                      std::numeric_limits<unsigned int>::max()};
        vs.outputVaryings.push_back(hugeVar);
        sh::ShaderVariable fsInput                = hugeVar;
        std::vector<gl::ProgramVaryingRef> merged = {
            {&vs.outputVaryings[0], &fsInput, gl::ShaderType::Vertex, gl::ShaderType::Fragment}};

        size_t outputs = 123u;
        EXPECT_FALSE(CountMaxVertexOutputs(vs, merged, /*isSeparable=*/false,
                                           gl::ShaderType::InvalidEnum, {}, &outputs));
        EXPECT_EQ(0u, outputs);
    }
}

}  // namespace
}  // namespace rx
