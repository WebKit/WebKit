/*
 * Copyright (C) 2010 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2012 Adobe Systems Incorporated
 * Copyright (C) 2012, 2016 Igalia S.L.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "ClipStack.h"

#include "Logging.h"
#include "TextureMapperGLHeaders.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <wtf/StdLibExtras.h>

namespace WebCore {

void ClipStack::push()
{
    clipStack.append(clipState);
    clipStateDirty = true;
}

void ClipStack::pop()
{
    if (clipStack.isEmpty())
        return;
    clipState = clipStack.last();
    clipStack.removeLast();
    clipStateDirty = true;
}

void ClipStack::reset(const IntRect& rect, ClipStack::YAxisMode mode)
{
    clipStack.clear();
    size = rect.size();
    yAxisMode = mode;
    clipState = State(rect);
    clipStateDirty = true;
}

void ClipStack::intersect(const IntRect& rect)
{
    clipState.scissorBox.intersect(rect);
    clipStateDirty = true;
}

void ClipStack::setStencilIndex(int stencilIndex)
{
    clipState.stencilIndex = stencilIndex;
    clipStateDirty = true;
}

// Uniform vectors that the fragment shader of TextureMapperShaderProgram declares besides the rounded rectangle
// clips, counting each scalar, vec2 and vec4 as one vector and each mat4 as four: u_textureSpaceMatrix,
// u_textureColorSpaceMatrix and u_yuvToRgb (12), u_gaussianKernel and u_gaussianKernelOffset
// (2 * GAUSSIAN_KERNEL_MAX_HALF_SIZE = 12), and u_opacity, u_filterAmount, u_color, u_texelSize, u_uvMax,
// u_gaussianKernelHalfSize, u_blurDirection and u_roundedRectNumber (8).
// Keep this in sync with fragmentTemplateCommon in TextureMapperShaderProgram.cpp.
static const unsigned s_fragmentUniformVectorsBesidesRoundedRects = 32;

// Each rounded rectangle clip takes 3 vec4 (u_roundedRect) and a mat4 (u_roundedRectInverseTransformMatrix).
static const unsigned s_fragmentUniformVectorsPerRoundedRect = 3 + 4;

// 0 until the first call, which happens with a current GL context: when a shader program is created or a clip
// is added. The compositing threads of all the pages share it, as they share the GPU.
static std::atomic<unsigned> s_roundedRectMaxClips { 0 };

static unsigned roundedRectMaxClipsFromGPU()
{
    GLint maxVectors = 0;
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_VECTORS, &maxVectors);
    if (maxVectors <= 0)
        return s_roundedRectMaxClipsCapacity; // Unknown (e.g. desktop GL without ES2 compatibility).
    unsigned available = static_cast<unsigned>(maxVectors) > s_fragmentUniformVectorsBesidesRoundedRects
        ? static_cast<unsigned>(maxVectors) - s_fragmentUniformVectorsBesidesRoundedRects : 0;
    unsigned clips = std::clamp(available / s_fragmentUniformVectorsPerRoundedRect, 1u, s_roundedRectMaxClipsCapacity);
    RELEASE_LOG(Compositing, "TextureMapper: up to %u rounded rectangle clips (GL_MAX_FRAGMENT_UNIFORM_VECTORS %d)", clips, maxVectors);
    return clips;
}

unsigned roundedRectMaxClips()
{
    unsigned clips = s_roundedRectMaxClips.load();
    if (!clips) {
        unsigned unset = 0;
        clips = roundedRectMaxClipsFromGPU();
        if (!s_roundedRectMaxClips.compare_exchange_strong(unset, clips))
            clips = unset; // Another thread set it first.
    }
    return clips;
}

void lowerRoundedRectMaxClips(unsigned clips)
{
    clips = std::max(clips, 1u);
    unsigned current = roundedRectMaxClips();
    while (clips < current && !s_roundedRectMaxClips.compare_exchange_weak(current, clips)) { }
    if (clips < current)
        RELEASE_LOG(Compositing, "TextureMapper: lowered to %u rounded rectangle clips, the shader with %u did not link", clips, current);
}

void ClipStack::addRoundedRect(const FloatRoundedRect& roundedRect, const TransformationMatrix& matrix)
{
    if (clipState.roundedRectCount >= roundedRectMaxClips())
        return;

    // Ensure that the vectors holding the components have the required size.
    m_roundedRectComponents.grow(s_roundedRectComponentsArraySize);
    m_roundedRectInverseTransformComponents.grow(s_roundedRectInverseTransformComponentsArraySize);

    // Copy the RoundedRect components to the appropriate position in the array.
    int basePosition = clipState.roundedRectCount * s_roundedRectComponentsPerRect;
    m_roundedRectComponents[basePosition] = roundedRect.rect().x();
    m_roundedRectComponents[basePosition + 1] = roundedRect.rect().y();
    m_roundedRectComponents[basePosition + 2] = roundedRect.rect().width();
    m_roundedRectComponents[basePosition + 3] = roundedRect.rect().height();
    m_roundedRectComponents[basePosition + 4] = roundedRect.radii().topLeft().width();
    m_roundedRectComponents[basePosition + 5] = roundedRect.radii().topLeft().height();
    m_roundedRectComponents[basePosition + 6] = roundedRect.radii().topRight().width();
    m_roundedRectComponents[basePosition + 7] = roundedRect.radii().topRight().height();
    m_roundedRectComponents[basePosition + 8] = roundedRect.radii().bottomLeft().width();
    m_roundedRectComponents[basePosition + 9] = roundedRect.radii().bottomLeft().height();
    m_roundedRectComponents[basePosition + 10] = roundedRect.radii().bottomRight().width();
    m_roundedRectComponents[basePosition + 11] = roundedRect.radii().bottomRight().height();

    // Copy the TransformationMatrix components to the appropriate position in the array.
    basePosition = clipState.roundedRectCount * s_roundedRectInverseTransformComponentsPerRect;
    memcpySpan(m_roundedRectInverseTransformComponents.mutableSpan().subspan(basePosition), std::span<const float, 16> { matrix.toColumnMajorFloatArray() }.first(s_roundedRectInverseTransformComponentsPerRect));

    clipState.roundedRectCount++;
}

void ClipStack::apply()
{
    if (clipState.scissorBox.isEmpty())
        return;

    glScissor(clipState.scissorBox.x(),
        (yAxisMode == YAxisMode::Inverted) ? size.height() - clipState.scissorBox.maxY() : clipState.scissorBox.y(),
        clipState.scissorBox.width(), clipState.scissorBox.height());
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glStencilFunc(GL_EQUAL, clipState.stencilIndex - 1, clipState.stencilIndex - 1);
    if (clipState.stencilIndex == 1)
        glDisable(GL_STENCIL_TEST);
    else
        glEnable(GL_STENCIL_TEST);
}

void ClipStack::applyIfNeeded()
{
    if (!clipStateDirty)
        return;

    clipStateDirty = false;
    apply();
}

} // namespace WebCore
