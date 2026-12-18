//
// Copyright 2023 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ProgramExecutableGL.cpp: Implementation of ProgramExecutableGL.

#include "libANGLE/renderer/gl/ProgramExecutableGL.h"

#include <string_view>

#include "GLSLANG/ShaderLang.h"
#include "common/FastVector.h"
#include "common/mathutil.h"
#include "common/span.h"
#include "common/string_utils.h"
#include "common/unsafe_buffers.h"
#include "libANGLE/Context.h"
#include "libANGLE/Program.h"
#include "libANGLE/Uniform.h"
#include "libANGLE/renderer/gl/ContextGL.h"
#include "libANGLE/renderer/gl/FunctionsGL.h"
#include "libANGLE/renderer/gl/RendererGL.h"
#include "libANGLE/renderer/gl/StateManagerGL.h"
#include "libANGLE/renderer/renderer_utils.h"
#include "platform/autogen/FeaturesGL_autogen.h"

namespace rx
{
namespace
{
// Returns the name of element |arrayIndex| of |uniform| in the native program.
std::string GetNativeUniformElementName(const gl::LinkedUniform &uniform,
                                        const std::string &name,
                                        const std::string &mappedName,
                                        unsigned int arrayIndex,
                                        bool passthroughShaders)
{
    // Remove the [0] that is added to the name of array uniforms.
    std::string_view mappedNameWithoutIndex = mappedName;
    if (uniform.isArray())
    {
        ASSERT(angle::EndsWith(mappedName, "[0]"));
        mappedNameWithoutIndex.remove_suffix(3);
    }

    // Unless the shaders are passed through, the translator extracts samplers out of structs (see
    // GetExtractedSamplerNameFromPath()) and flattens arrays of arrays of opaque uniforms.  In both
    // cases, the native uniform is a (possibly flattened) array in which the element can be found
    // at the outer array offset calculated by the front-end, plus the index in the innermost
    // array.
    if (!passthroughShaders && (uniform.isSampler() || uniform.isImage()))
    {
        const bool isSamplerInStruct = uniform.isSampler() && name.find('.') != std::string::npos;
        if (isSamplerInStruct || mappedNameWithoutIndex.find('[') != std::string_view::npos)
        {
            const std::string nativeName =
                isSamplerInStruct ? sh::GetExtractedSamplerNameFromPath(RemoveArraySubscripts(name))
                                  : RemoveArraySubscripts(mappedName);

            // Element 0 can be referred to by the name of the array itself, which is also the name
            // of the uniform if it's not an array.
            const unsigned int flattenedIndex = uniform.getOuterArrayOffset() + arrayIndex;
            if (flattenedIndex == 0)
            {
                return nativeName;
            }
            return nativeName + "[" + std::to_string(flattenedIndex) + "]";
        }
    }

    // From the GLES 3.0.5 spec:
    // "Locations for sequential array indices are not required to be sequential."
    if (uniform.isArray())
    {
        return std::string(mappedNameWithoutIndex) + "[" + std::to_string(arrayIndex) + "]";
    }
    return mappedName;
}
}  // anonymous namespace

ProgramExecutableGL::ProgramExecutableGL(const gl::ProgramExecutable *executable)
    : ProgramExecutableImpl(executable),
      mTransposeUniformMatricesOnCpu(false),
      mClipDistanceEnabledUniformLocation(-1),
      mClipOriginUniformLocation(-1),
      mMultiviewBaseViewLayerIndexUniformLocation(-1),
      mProgramID(0),
      mFunctions(nullptr),
      mStateManager(nullptr)
{}

ProgramExecutableGL::~ProgramExecutableGL() {}

void ProgramExecutableGL::destroy(const gl::Context *context) {}

void ProgramExecutableGL::reset()
{
    mUniformRealLocationMap.clear();
    mUniformBlockRealLocationMap.clear();

    mTransposeUniformMatricesOnCpu              = false;
    mClipDistanceEnabledUniformLocation         = -1;
    mClipOriginUniformLocation                  = -1;
    mMultiviewBaseViewLayerIndexUniformLocation = -1;
}

void ProgramExecutableGL::postLink(const FunctionsGL *functions,
                                   StateManagerGL *stateManager,
                                   const angle::FeaturesGL &features,
                                   GLuint programID,
                                   bool passthroughShaders)
{
    // Cache the following so the executable is capable of making the appropriate GL calls without
    // having to involve ProgramGL.
    mProgramID                     = programID;
    mFunctions                     = functions;
    mStateManager                  = stateManager;
    mTransposeUniformMatricesOnCpu = features.transposeUniformMatricesOnCpu.enabled;

    // Query the uniform information
    ASSERT(mUniformRealLocationMap.empty());
    const auto &uniformLocations = mExecutable->getUniformLocations();
    const auto &uniforms         = mExecutable->getUniforms();
    mUniformRealLocationMap.resize(uniformLocations.size(), GL_INVALID_INDEX);
    for (size_t uniformLocation = 0; uniformLocation < uniformLocations.size(); uniformLocation++)
    {
        const auto &entry = uniformLocations[uniformLocation];
        if (!entry.used())
        {
            continue;
        }

        const gl::LinkedUniform &uniform     = uniforms[entry.index];
        const std::string &uniformName       = mExecutable->getUniformNames()[entry.index];
        const std::string &uniformMappedName = mExecutable->getUniformMappedNames()[entry.index];
        const std::string fullName           = GetNativeUniformElementName(
            uniform, uniformName, uniformMappedName, entry.arrayIndex, passthroughShaders);

        GLint realLocation = functions->getUniformLocation(programID, fullName.c_str());
        mUniformRealLocationMap[uniformLocation] = realLocation;
    }

    if (features.emulateClipDistanceState.enabled && mExecutable->hasClipDistance())
    {
        ASSERT(functions->standard == STANDARD_GL_ES);
        mClipDistanceEnabledUniformLocation =
            functions->getUniformLocation(programID, "angle_ClipDistanceEnabled");
        ASSERT(mClipDistanceEnabledUniformLocation != -1);
    }

    if (features.emulateClipOrigin.enabled)
    {
        ASSERT(functions->standard == STANDARD_GL_ES);
        mClipOriginUniformLocation = functions->getUniformLocation(programID, "angle_ClipOrigin");
    }

    if (mExecutable->usesMultiview())
    {
        mMultiviewBaseViewLayerIndexUniformLocation =
            functions->getUniformLocation(programID, "multiviewBaseViewLayerIndex");
        ASSERT(mMultiviewBaseViewLayerIndexUniformLocation != -1);
    }
}

void ProgramExecutableGL::updateEnabledClipDistances(uint8_t enabledClipDistancesPacked) const
{
    ASSERT(mExecutable->hasClipDistance());
    ASSERT(mClipDistanceEnabledUniformLocation != -1);

    ASSERT(mFunctions->programUniform1ui != nullptr);
    mFunctions->programUniform1ui(mProgramID, mClipDistanceEnabledUniformLocation,
                                  enabledClipDistancesPacked);
}

void ProgramExecutableGL::updateEmulatedClipOrigin(gl::ClipOrigin origin) const
{
    if (mClipOriginUniformLocation == -1)
    {
        // A driver may optimize away the uniform when gl_Position.y is always zero.
        return;
    }

    const float originValue = (origin == gl::ClipOrigin::LowerLeft) ? 1.0f : -1.0f;
    if (mFunctions->programUniform1f != nullptr)
    {
        mFunctions->programUniform1f(mProgramID, mClipOriginUniformLocation, originValue);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform1f(mClipOriginUniformLocation, originValue);
    }
}

void ProgramExecutableGL::enableLayeredRenderingPath(int baseViewIndex) const
{
    ASSERT(mExecutable->usesMultiview());
    ASSERT(mMultiviewBaseViewLayerIndexUniformLocation != -1);

    ASSERT(mFunctions->programUniform1i != nullptr);
    mFunctions->programUniform1i(mProgramID, mMultiviewBaseViewLayerIndexUniformLocation,
                                 baseViewIndex);
}

void ProgramExecutableGL::setUniform1fv(GLint location, GLsizei count, const GLfloat *v)
{
    if (mFunctions->programUniform1fv != nullptr)
    {
        mFunctions->programUniform1fv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform1fv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform2fv(GLint location, GLsizei count, const GLfloat *v)
{
    if (mFunctions->programUniform2fv != nullptr)
    {
        mFunctions->programUniform2fv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform2fv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform3fv(GLint location, GLsizei count, const GLfloat *v)
{
    if (mFunctions->programUniform3fv != nullptr)
    {
        mFunctions->programUniform3fv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform3fv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform4fv(GLint location, GLsizei count, const GLfloat *v)
{
    if (mFunctions->programUniform4fv != nullptr)
    {
        mFunctions->programUniform4fv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform4fv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform1iv(GLint location, GLsizei count, const GLint *v)
{
    if (mFunctions->programUniform1iv != nullptr)
    {
        mFunctions->programUniform1iv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform1iv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform2iv(GLint location, GLsizei count, const GLint *v)
{
    if (mFunctions->programUniform2iv != nullptr)
    {
        mFunctions->programUniform2iv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform2iv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform3iv(GLint location, GLsizei count, const GLint *v)
{
    if (mFunctions->programUniform3iv != nullptr)
    {
        mFunctions->programUniform3iv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform3iv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform4iv(GLint location, GLsizei count, const GLint *v)
{
    if (mFunctions->programUniform4iv != nullptr)
    {
        mFunctions->programUniform4iv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform4iv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform1uiv(GLint location, GLsizei count, const GLuint *v)
{
    if (mFunctions->programUniform1uiv != nullptr)
    {
        mFunctions->programUniform1uiv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform1uiv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform2uiv(GLint location, GLsizei count, const GLuint *v)
{
    if (mFunctions->programUniform2uiv != nullptr)
    {
        mFunctions->programUniform2uiv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform2uiv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform3uiv(GLint location, GLsizei count, const GLuint *v)
{
    if (mFunctions->programUniform3uiv != nullptr)
    {
        mFunctions->programUniform3uiv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform3uiv(uniLoc(location), count, v);
    }
}

void ProgramExecutableGL::setUniform4uiv(GLint location, GLsizei count, const GLuint *v)
{
    if (mFunctions->programUniform4uiv != nullptr)
    {
        mFunctions->programUniform4uiv(mProgramID, uniLoc(location), count, v);
    }
    else
    {
        mStateManager->useProgram(mProgramID);
        mFunctions->uniform4uiv(uniLoc(location), count, v);
    }
}

template <size_t Cols, size_t Rows, typename ProgramUniformFunc, typename UniformFunc>
void ProgramExecutableGL::setUniformMatrixfv(GLint location,
                                             GLsizei count,
                                             GLboolean transpose,
                                             const GLfloat *value,
                                             ProgramUniformFunc programUniformFunc,
                                             UniformFunc uniformFunc)
{
    const GLint realLocation = uniLoc(location);
    auto upload              = [this, realLocation, count, programUniformFunc, uniformFunc](
                                   GLboolean uploadTranspose, const GLfloat *uploadValue) {
        if (programUniformFunc != nullptr)
        {
            programUniformFunc(mProgramID, realLocation, count, uploadTranspose, uploadValue);
        }
        else
        {
            mStateManager->useProgram(mProgramID);
            uniformFunc(realLocation, count, uploadTranspose, uploadValue);
        }
    };

    if (transpose == GL_FALSE || !mTransposeUniformMatricesOnCpu)
    {
        upload(transpose != GL_FALSE ? GL_TRUE : GL_FALSE, value);
        return;
    }

    if (count <= 0 || value == nullptr || realLocation == -1)
    {
        return;
    }

    constexpr size_t kMatrixComponents = Cols * Rows;
    const size_t elementCount          = static_cast<size_t>(count);
    const size_t totalComponents =
        angle::base::CheckMul(elementCount, kMatrixComponents).ValueOrDie();

    // SAFETY: ProgramExecutable::clampMatrixUniformCount bounds `count` to at most the
    // caller-supplied count and remaining declared array elements, and the GLES API contract
    // guarantees `value` holds at least `count * Cols * Rows` floats when `count > 0`.
    const angle::Span<const GLfloat> src =
        ANGLE_UNSAFE_BUFFERS(angle::Span<const GLfloat>(value, totalComponents));

    // Inline storage for up to 128 floats (8 mat4s), spilling to heap for larger arrays.
    angle::FastVector<GLfloat, 128> transposed(totalComponents);
    for (size_t i = 0; i < elementCount; ++i)
    {
        const size_t base = i * kMatrixComponents;
        for (size_t col = 0; col < Cols; ++col)
        {
            for (size_t row = 0; row < Rows; ++row)
            {
                transposed[base + col * Rows + row] = src[base + row * Cols + col];
            }
        }
    }

    upload(GL_FALSE, transposed.data());
}

void ProgramExecutableGL::setUniformMatrix2fv(GLint location,
                                              GLsizei count,
                                              GLboolean transpose,
                                              const GLfloat *value)
{
    setUniformMatrixfv<2, 2>(location, count, transpose, value, mFunctions->programUniformMatrix2fv,
                             mFunctions->uniformMatrix2fv);
}

void ProgramExecutableGL::setUniformMatrix3fv(GLint location,
                                              GLsizei count,
                                              GLboolean transpose,
                                              const GLfloat *value)
{
    setUniformMatrixfv<3, 3>(location, count, transpose, value, mFunctions->programUniformMatrix3fv,
                             mFunctions->uniformMatrix3fv);
}

void ProgramExecutableGL::setUniformMatrix4fv(GLint location,
                                              GLsizei count,
                                              GLboolean transpose,
                                              const GLfloat *value)
{
    setUniformMatrixfv<4, 4>(location, count, transpose, value, mFunctions->programUniformMatrix4fv,
                             mFunctions->uniformMatrix4fv);
}

void ProgramExecutableGL::setUniformMatrix2x3fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    setUniformMatrixfv<2, 3>(location, count, transpose, value,
                             mFunctions->programUniformMatrix2x3fv, mFunctions->uniformMatrix2x3fv);
}

void ProgramExecutableGL::setUniformMatrix3x2fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    setUniformMatrixfv<3, 2>(location, count, transpose, value,
                             mFunctions->programUniformMatrix3x2fv, mFunctions->uniformMatrix3x2fv);
}

void ProgramExecutableGL::setUniformMatrix2x4fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    setUniformMatrixfv<2, 4>(location, count, transpose, value,
                             mFunctions->programUniformMatrix2x4fv, mFunctions->uniformMatrix2x4fv);
}

void ProgramExecutableGL::setUniformMatrix4x2fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    setUniformMatrixfv<4, 2>(location, count, transpose, value,
                             mFunctions->programUniformMatrix4x2fv, mFunctions->uniformMatrix4x2fv);
}

void ProgramExecutableGL::setUniformMatrix3x4fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    setUniformMatrixfv<3, 4>(location, count, transpose, value,
                             mFunctions->programUniformMatrix3x4fv, mFunctions->uniformMatrix3x4fv);
}

void ProgramExecutableGL::setUniformMatrix4x3fv(GLint location,
                                                GLsizei count,
                                                GLboolean transpose,
                                                const GLfloat *value)
{
    setUniformMatrixfv<4, 3>(location, count, transpose, value,
                             mFunctions->programUniformMatrix4x3fv, mFunctions->uniformMatrix4x3fv);
}

void ProgramExecutableGL::getUniformfv(const gl::Context *context,
                                       GLint location,
                                       GLfloat *params) const
{
    mFunctions->getUniformfv(mProgramID, uniLoc(location), params);
}

void ProgramExecutableGL::getUniformiv(const gl::Context *context,
                                       GLint location,
                                       GLint *params) const
{
    mFunctions->getUniformiv(mProgramID, uniLoc(location), params);
}

void ProgramExecutableGL::getUniformuiv(const gl::Context *context,
                                        GLint location,
                                        GLuint *params) const
{
    mFunctions->getUniformuiv(mProgramID, uniLoc(location), params);
}

void ProgramExecutableGL::setUniformBlockBinding(GLuint uniformBlockIndex,
                                                 GLuint uniformBlockBinding)
{
    // Lazy init
    if (mUniformBlockRealLocationMap.empty())
    {
        mUniformBlockRealLocationMap.reserve(mExecutable->getUniformBlocks().size());
        for (const gl::InterfaceBlock &uniformBlock : mExecutable->getUniformBlocks())
        {
            const std::string &mappedNameWithIndex = uniformBlock.mappedNameWithArrayIndex();
            GLuint blockIndex =
                mFunctions->getUniformBlockIndex(mProgramID, mappedNameWithIndex.c_str());
            mUniformBlockRealLocationMap.push_back(blockIndex);
        }
    }

    const GLuint realBlockIndex = mUniformBlockRealLocationMap[uniformBlockIndex];
    if (realBlockIndex != GL_INVALID_INDEX)
    {
        mFunctions->uniformBlockBinding(mProgramID, realBlockIndex, uniformBlockBinding);
    }
}

void ProgramExecutableGL::reapplyUBOBindings()
{
    const std::vector<gl::InterfaceBlock> &blocks = mExecutable->getUniformBlocks();
    for (size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex)
    {
        if (blocks[blockIndex].activeShaders().any())
        {
            const GLuint index = static_cast<GLuint>(blockIndex);
            setUniformBlockBinding(index, mExecutable->getUniformBlockBinding(index));
        }
    }
}

void ProgramExecutableGL::syncUniformBlockBindings()
{
    for (size_t uniformBlockIndex : mDirtyUniformBlockBindings)
    {
        const GLuint index = static_cast<GLuint>(uniformBlockIndex);
        setUniformBlockBinding(index, mExecutable->getUniformBlockBinding(index));
    }

    mDirtyUniformBlockBindings.reset();
}
}  // namespace rx
