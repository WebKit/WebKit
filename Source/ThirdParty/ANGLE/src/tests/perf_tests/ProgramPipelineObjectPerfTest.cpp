//
// Copyright 2022 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ProgramPipelineObjectPerfTest:
//   Performance tests switching program stages of a pipeline.
//

#include "ANGLEPerfTest.h"

#include <array>
#include <sstream>
#include <vector>

#include "common/vector_utils.h"
#include "util/shader_utils.h"

using namespace angle;

namespace
{

constexpr unsigned int kIterationsPerStep = 1024;

enum class Mode
{
    // Replace the vertex and fragment programs of a single pipeline before every draw.
    RelinkAllStages,
    // Replace only the fragment program of a single pipeline before every draw.
    RelinkFragmentStage,
    // Bind a different, already linked pipeline before every draw.
    BindPipelines,
    // Draw with a single pipeline that never changes, as a baseline for the cost of a draw.
    NoChange,
    // Like RelinkAllStages, but cycle through many combinations of vertex and fragment programs.
    ManyCombinations,
};

struct ProgramPipelineObjectParams final : public RenderTestParams
{
    ProgramPipelineObjectParams()
    {
        iterationsPerStep = kIterationsPerStep;

        majorVersion = 3;
        minorVersion = 1;
        windowWidth  = 256;
        windowHeight = 256;
    }

    std::string story() const override
    {
        std::stringstream strstr;
        strstr << RenderTestParams::story();

        if (eglParameters.deviceType == EGL_PLATFORM_ANGLE_DEVICE_TYPE_NULL_ANGLE)
        {
            strstr << "_null";
        }

        switch (mode)
        {
            case Mode::RelinkAllStages:
                break;
            case Mode::RelinkFragmentStage:
                strstr << "_relink_fragment";
                break;
            case Mode::BindPipelines:
                strstr << "_bind_pipelines";
                break;
            case Mode::NoChange:
                strstr << "_no_change";
                break;
            case Mode::ManyCombinations:
                strstr << "_many_combinations";
                break;
        }

        if (warmUpPipelineCacheAtLink)
        {
            strstr << "_warm_up_at_link";
        }

        if (graphicsPipelineLibrary)
        {
            strstr << "_gpl";
        }

        return strstr.str();
    }

    Mode mode = Mode::RelinkAllStages;

    // Force pipeline cache warm up at link time, as program pipelines are relinked at every draw.
    bool warmUpPipelineCacheAtLink = false;

    // Use VK_EXT_graphics_pipeline_library if available, even where it is disabled by default.
    bool graphicsPipelineLibrary = false;
};

std::ostream &operator<<(std::ostream &os, const ProgramPipelineObjectParams &params)
{
    os << params.backendAndStory().substr(1);
    return os;
}

class ProgramPipelineObjectBenchmark
    : public ANGLERenderTest,
      public ::testing::WithParamInterface<ProgramPipelineObjectParams>
{
  public:
    ProgramPipelineObjectBenchmark();

    void initializeBenchmark() override;
    void destroyBenchmark() override;
    void drawBenchmark() override;

  protected:
    std::vector<GLuint> mVertProgs;
    std::vector<GLuint> mFragProgs;
    std::vector<GLint> mRedLocations;
    std::vector<GLint> mGreenLocations;
    std::vector<GLuint> mPpos;
    GLuint mBuffer = 0;
};

ProgramPipelineObjectBenchmark::ProgramPipelineObjectBenchmark()
    : ANGLERenderTest("ProgramPipelineObject", GetParam())
{}

void ProgramPipelineObjectBenchmark::initializeBenchmark()
{
    const ProgramPipelineObjectParams &params = GetParam();

    // Create separable vertex and fragment programs.  Each program is slightly different, so that
    // every combination results in a different pipeline.
    const size_t programCount = params.mode == Mode::ManyCombinations ? 4 : 2;
    for (size_t index = 0; index < programCount; ++index)
    {
        std::stringstream vertStream;
        vertStream << R"(#version 310 es
in vec4 )" << essl31_shaders::PositionAttrib()
                   << R"(;
void main()
{
    gl_Position = vec4()"
                   << essl31_shaders::PositionAttrib() << ".xy, 0." << index << R"(, 1.0);
})";
        const std::string vertSource = vertStream.str();
        const GLchar *vertString     = vertSource.c_str();

        std::stringstream fragStream;
        fragStream << R"(#version 310 es
precision highp float;
uniform float redColorIn;
uniform float greenColorIn;
out vec4 my_FragColor;
void main()
{
    my_FragColor = vec4(redColorIn, greenColorIn, )"
                   << "0." << index << R"(, 1.0);
})";
        const std::string fragSource = fragStream.str();
        const GLchar *fragString     = fragSource.c_str();

        const GLuint vertProg = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, &vertString);
        ASSERT_NE(vertProg, 0u);
        mVertProgs.push_back(vertProg);

        const GLuint fragProg = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, &fragString);
        ASSERT_NE(fragProg, 0u);
        mFragProgs.push_back(fragProg);

        mRedLocations.push_back(glGetUniformLocation(fragProg, "redColorIn"));
        ASSERT_NE(mRedLocations.back(), -1);
        mGreenLocations.push_back(glGetUniformLocation(fragProg, "greenColorIn"));
        ASSERT_NE(mGreenLocations.back(), -1);
    }

    // BindPipelines switches between two complete pipelines, the other modes modify one pipeline.
    mPpos.resize(params.mode == Mode::BindPipelines ? 2 : 1);
    glGenProgramPipelines(static_cast<GLsizei>(mPpos.size()), mPpos.data());
    for (size_t index = 0; index < mPpos.size(); ++index)
    {
        glUseProgramStages(mPpos[index], GL_VERTEX_SHADER_BIT, mVertProgs[index]);
        glUseProgramStages(mPpos[index], GL_FRAGMENT_SHADER_BIT, mFragProgs[index]);
    }
    glBindProgramPipeline(mPpos[0]);

    // All vertex programs use the same attribute location.
    const GLint positionLocation =
        glGetAttribLocation(mVertProgs[0], essl31_shaders::PositionAttrib());
    ASSERT_NE(positionLocation, -1);

    const std::array<Vector3, 6> kQuadVertices = {{
        Vector3(-1.0f, 1.0f, 0.5f),
        Vector3(-1.0f, -1.0f, 0.5f),
        Vector3(1.0f, -1.0f, 0.5f),
        Vector3(-1.0f, 1.0f, 0.5f),
        Vector3(1.0f, -1.0f, 0.5f),
        Vector3(1.0f, 1.0f, 0.5f),
    }};

    glGenBuffers(1, &mBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, mBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kQuadVertices), kQuadVertices.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(positionLocation, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
    glEnableVertexAttribArray(positionLocation);

    // Keep the GPU cost of each draw negligible, so the CPU cost of changing the pipeline is what
    // gets measured.
    glViewport(0, 0, 1, 1);

    ASSERT_GL_NO_ERROR();
}

void ProgramPipelineObjectBenchmark::destroyBenchmark()
{
    glDeleteBuffers(1, &mBuffer);
    glDeleteProgramPipelines(static_cast<GLsizei>(mPpos.size()), mPpos.data());
    for (GLuint program : mVertProgs)
    {
        glDeleteProgram(program);
    }
    for (GLuint program : mFragProgs)
    {
        glDeleteProgram(program);
    }
}

void ProgramPipelineObjectBenchmark::drawBenchmark()
{
    const ProgramPipelineObjectParams &params = GetParam();
    const size_t programCount                 = mFragProgs.size();

    for (unsigned int iteration = 0; iteration < params.iterationsPerStep; ++iteration)
    {
        size_t fragIndex = 0;

        switch (params.mode)
        {
            case Mode::RelinkAllStages:
                fragIndex = iteration % programCount;
                glUseProgramStages(mPpos[0], GL_VERTEX_SHADER_BIT, mVertProgs[fragIndex]);
                glUseProgramStages(mPpos[0], GL_FRAGMENT_SHADER_BIT, mFragProgs[fragIndex]);
                break;
            case Mode::RelinkFragmentStage:
                fragIndex = iteration % programCount;
                glUseProgramStages(mPpos[0], GL_FRAGMENT_SHADER_BIT, mFragProgs[fragIndex]);
                break;
            case Mode::BindPipelines:
                fragIndex = iteration % mPpos.size();
                glBindProgramPipeline(mPpos[fragIndex]);
                break;
            case Mode::NoChange:
                break;
            case Mode::ManyCombinations:
            {
                // The vertex program changes on every draw, and the fragment program changes every
                // programCount draws, which goes through every combination.
                const size_t vertIndex = iteration % programCount;
                fragIndex              = (iteration / programCount) % programCount;
                glUseProgramStages(mPpos[0], GL_VERTEX_SHADER_BIT, mVertProgs[vertIndex]);
                glUseProgramStages(mPpos[0], GL_FRAGMENT_SHADER_BIT, mFragProgs[fragIndex]);
                break;
            }
        }

        // Alternate the output color between red and green.
        const GLfloat red = static_cast<GLfloat>(iteration % 2);
        glProgramUniform1f(mFragProgs[fragIndex], mRedLocations[fragIndex], red);
        glProgramUniform1f(mFragProgs[fragIndex], mGreenLocations[fragIndex], 1.0f - red);

        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    ASSERT_GL_NO_ERROR();
}

using namespace egl_platform;

ProgramPipelineObjectParams ProgramPipelineObjectVulkanParams(Mode mode)
{
    ProgramPipelineObjectParams params;
    params.eglParameters = VULKAN();
    params.mode          = mode;
    return params;
}

ProgramPipelineObjectParams ProgramPipelineObjectVulkanNullParams(Mode mode)
{
    ProgramPipelineObjectParams params;
    params.eglParameters = VULKAN_NULL();
    params.mode          = mode;
    return params;
}

ProgramPipelineObjectParams ProgramPipelineObjectVulkanWarmUpParams(Mode mode)
{
    ProgramPipelineObjectParams params = ProgramPipelineObjectVulkanParams(mode);
    params.eglParameters.enable(Feature::WarmUpPipelineCacheAtLink);
    params.warmUpPipelineCacheAtLink = true;
    return params;
}

ProgramPipelineObjectParams ProgramPipelineObjectVulkanGraphicsPipelineLibraryParams(Mode mode)
{
    ProgramPipelineObjectParams params = ProgramPipelineObjectVulkanParams(mode);
    params.eglParameters.enable(Feature::AllowGraphicsPipelineLibraryForTesting);
    params.graphicsPipelineLibrary = true;
    return params;
}

// Test performance of changing the programs of a pipeline before a draw.
TEST_P(ProgramPipelineObjectBenchmark, Run)
{
    run();
}

ANGLE_INSTANTIATE_TEST(
    ProgramPipelineObjectBenchmark,
    ProgramPipelineObjectVulkanParams(Mode::RelinkAllStages),
    ProgramPipelineObjectVulkanNullParams(Mode::RelinkAllStages),
    ProgramPipelineObjectVulkanWarmUpParams(Mode::RelinkAllStages),
    ProgramPipelineObjectVulkanGraphicsPipelineLibraryParams(Mode::RelinkAllStages),
    ProgramPipelineObjectVulkanParams(Mode::RelinkFragmentStage),
    ProgramPipelineObjectVulkanWarmUpParams(Mode::RelinkFragmentStage),
    ProgramPipelineObjectVulkanGraphicsPipelineLibraryParams(Mode::RelinkFragmentStage),
    ProgramPipelineObjectVulkanParams(Mode::BindPipelines),
    ProgramPipelineObjectVulkanWarmUpParams(Mode::BindPipelines),
    ProgramPipelineObjectVulkanParams(Mode::NoChange),
    ProgramPipelineObjectVulkanParams(Mode::ManyCombinations),
    ProgramPipelineObjectVulkanWarmUpParams(Mode::ManyCombinations),
    ProgramPipelineObjectVulkanGraphicsPipelineLibraryParams(Mode::ManyCombinations));

}  // anonymous namespace
