//
// Copyright 2019 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// ContextCGL:
//   Mac-specific subclass of ContextGL.
//

#include "libANGLE/renderer/gl/cgl/ContextCGL.h"

#include "libANGLE/Context.h"
#include "libANGLE/Display.h"
#include "libANGLE/renderer/gl/cgl/DisplayCGL.h"

namespace rx
{

ContextCGL::ContextCGL(DisplayCGL *display,
                       const gl::State &state,
                       gl::ErrorSet *errorSet,
                       const std::shared_ptr<RendererGL> &renderer,
                       bool usesDiscreteGPU)
    : ContextGL(state, errorSet, renderer, RobustnessVideoMemoryPurgeStatus::NOT_REQUESTED),
      mUsesDiscreteGpu(usesDiscreteGPU),
      mReleasedDiscreteGpu(true)
{
    if (mUsesDiscreteGpu && !display->referenceDiscreteGPU().isError())
    {
        mReleasedDiscreteGpu = false;
    }
}

egl::Error ContextCGL::releaseHighPowerGPU(gl::Context *context)
{
    if (!mUsesDiscreteGpu)
    {
        return egl::NoError();
    }

    std::lock_guard<angle::SimpleMutex> lock(mDiscreteGPUMutex);
    if (!mReleasedDiscreteGpu)
    {
        mReleasedDiscreteGpu = true;
        GetImplAs<DisplayCGL>(context->getDisplay())->unreferenceDiscreteGPU();
    }

    return egl::NoError();
}

egl::Error ContextCGL::reacquireHighPowerGPU(gl::Context *context)
{
    if (!mUsesDiscreteGpu)
    {
        return egl::NoError();
    }

    std::lock_guard<angle::SimpleMutex> lock(mDiscreteGPUMutex);
    if (mReleasedDiscreteGpu)
    {
        const egl::Error error =
            GetImplAs<DisplayCGL>(context->getDisplay())->referenceDiscreteGPU();
        if (!error.isError())
        {
            mReleasedDiscreteGpu = false;
        }
        return error;
    }

    return egl::NoError();
}

void ContextCGL::onDestroy(const gl::Context *context)
{
    if (mUsesDiscreteGpu)
    {
        std::lock_guard<angle::SimpleMutex> lock(mDiscreteGPUMutex);
        if (!mReleasedDiscreteGpu)
        {
            mReleasedDiscreteGpu = true;
            GetImplAs<DisplayCGL>(context->getDisplay())->unreferenceDiscreteGPU();
        }
    }
    ContextGL::onDestroy(context);
}

}  // namespace rx
