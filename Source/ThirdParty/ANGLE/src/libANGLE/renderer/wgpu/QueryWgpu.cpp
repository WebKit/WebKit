//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// QueryWgpu.cpp:
//    Implements the class methods for QueryWgpu.
//

#include "libANGLE/renderer/wgpu/QueryWgpu.h"

#include "common/debug.h"
#include "common/unsafe_buffers.h"
#include "libANGLE/renderer/wgpu/ContextWgpu.h"

namespace rx
{

namespace
{
bool IsOcclusionQuery(gl::QueryType type)
{
    return type == gl::QueryType::AnySamples || type == gl::QueryType::AnySamplesConservative;
}

angle::Result HandleUnsupportedQueryType(ContextWgpu *contextWgpu, const char *function)
{
    contextWgpu->handleError(GL_INVALID_OPERATION, "The query type is not supported", __FILE__,
                             function, __LINE__);
    return angle::Result::Stop;
}
}  // namespace

QueryWgpu::QueryWgpu(gl::QueryType type) : QueryImpl(type) {}

QueryWgpu::~QueryWgpu() {}

angle::Result QueryWgpu::begin(const gl::Context *context)
{
    ContextWgpu *contextWgpu = GetImplAs<ContextWgpu>(context);

    // The results of the previous use of the query are dropped, even when they are still pending.
    mRenderPassResults.clear();
    mResult = 0;

    switch (getType())
    {
        case gl::QueryType::AnySamples:
        case gl::QueryType::AnySamplesConservative:
            return contextWgpu->onOcclusionQueryBegin();
        case gl::QueryType::TransformFeedbackPrimitivesWritten:
            // The back end does not support any transform feedback varying, so transform feedback
            // cannot be active and the result is 0.
            return angle::Result::Continue;
        default:
            UNIMPLEMENTED();
            return HandleUnsupportedQueryType(contextWgpu, ANGLE_FUNCTION);
    }
}

angle::Result QueryWgpu::end(const gl::Context *context)
{
    if (IsOcclusionQuery(getType()))
    {
        GetImplAs<ContextWgpu>(context)->onOcclusionQueryEnd();
    }
    return angle::Result::Continue;
}

angle::Result QueryWgpu::queryCounter(const gl::Context *context)
{
    UNIMPLEMENTED();
    return HandleUnsupportedQueryType(GetImplAs<ContextWgpu>(context), ANGLE_FUNCTION);
}

template <typename T>
angle::Result QueryWgpu::getResultImpl(const gl::Context *context, T *params)
{
    if (!mRenderPassResults.empty())
    {
        bool available = false;
        ANGLE_TRY(
            readRenderPassResults(GetImplAs<ContextWgpu>(context), /*wait=*/true, &available));
        ASSERT(available);
    }

    *params = static_cast<T>(mResult);
    return angle::Result::Continue;
}

angle::Result QueryWgpu::getResult(const gl::Context *context, GLint *params)
{
    return getResultImpl(context, params);
}

angle::Result QueryWgpu::getResult(const gl::Context *context, GLuint *params)
{
    return getResultImpl(context, params);
}

angle::Result QueryWgpu::getResult(const gl::Context *context, GLint64 *params)
{
    return getResultImpl(context, params);
}

angle::Result QueryWgpu::getResult(const gl::Context *context, GLuint64 *params)
{
    return getResultImpl(context, params);
}

angle::Result QueryWgpu::isResultAvailable(const gl::Context *context, bool *available)
{
    if (mRenderPassResults.empty())
    {
        *available = true;
        return angle::Result::Continue;
    }
    return readRenderPassResults(GetImplAs<ContextWgpu>(context), /*wait=*/false, available);
}

void QueryWgpu::addRenderPassResult(ContextWgpu *contextWgpu,
                                    std::shared_ptr<webgpu::OcclusionQueryResults> results,
                                    uint32_t queryIndex)
{
    ASSERT(IsOcclusionQuery(getType()));
    mRenderPassResults.push_back({std::move(results), queryIndex});

    // The render pass is resolved in the commands that are recorded now.
    mRenderPassResultsSubmitSerial = contextWgpu->getSubmitSerial() + 1;
}

angle::Result QueryWgpu::readRenderPassResults(ContextWgpu *contextWgpu,
                                               bool wait,
                                               bool *outAvailable)
{
    ASSERT(!mRenderPassResults.empty());

    // The results cannot be read back before the commands that resolve them are submitted. This
    // also lets a result that is polled become available without a flush from the application.
    if (contextWgpu->getSubmitSerial() < mRenderPassResultsSubmitSerial)
    {
        ANGLE_TRY(contextWgpu->flush(webgpu::RenderPassClosureReason::OcclusionQueryResult));
    }
    ASSERT(contextWgpu->getSubmitSerial() >= mRenderPassResultsSubmitSerial);

    for (const RenderPassResult &result : mRenderPassResults)
    {
        result.results->map(contextWgpu);
    }

    *outAvailable = false;
    for (const RenderPassResult &result : mRenderPassResults)
    {
        bool available = false;
        ANGLE_TRY(result.results->read(contextWgpu, wait, &available));
        if (!available)
        {
            ASSERT(!wait);
            return angle::Result::Continue;
        }
    }

    for (const RenderPassResult &result : mRenderPassResults)
    {
        if (result.results->getSampleCount(result.queryIndex) != 0)
        {
            mResult = 1;
        }
    }
    mRenderPassResults.clear();

    *outAvailable = true;
    return angle::Result::Continue;
}

namespace webgpu
{
void OcclusionQueryResults::recordCopy(ContextWgpu *contextWgpu,
                                       const CommandEncoderHandle &commandEncoder,
                                       const BufferHandle &resolveBuffer,
                                       uint32_t queryCount)
{
    ASSERT(!mBuffer);
    ASSERT(queryCount > 0);

    const DawnProcTable *wgpu = GetProcs(contextWgpu);
    const uint64_t size       = queryCount * sizeof(uint64_t);

    WGPUBufferDescriptor bufferDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
    bufferDesc.size                 = size;
    bufferDesc.usage                = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
    webgpu::GetPerfCounters().buffers++;
    mBuffer                         = BufferHandle::Acquire(
        wgpu, wgpu->deviceCreateBuffer(contextWgpu->getDevice().get(), &bufferDesc));

    wgpu->commandEncoderCopyBufferToBuffer(commandEncoder.get(), resolveBuffer.get(), 0,
                                           mBuffer.get(), 0, size);
    mSampleCounts.resize(queryCount, 0);
}

void OcclusionQueryResults::map(ContextWgpu *contextWgpu)
{
    if (!mBuffer || mMapStarted)
    {
        return;
    }

    // The callback has no state, so that the results can be released while the mapping is
    // pending. It may run spontaneously, so that such a mapping completes without a wait for its
    // future: an implementation keeps the future of a WGPUCallbackMode_WaitAnyOnly callback until
    // a wait runs the callback. The state of the buffer tells whether the mapping succeeded.
    WGPUBufferMapCallbackInfo mapCallback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    mapCallback.mode                      = WGPUCallbackMode_AllowSpontaneous;
    mapCallback.callback = [](WGPUMapAsyncStatus, WGPUStringView, void *, void *) {};

    const DawnProcTable *wgpu = GetProcs(contextWgpu);
    mMapFuture  = wgpu->bufferMapAsync(mBuffer.get(), WGPUMapMode_Read, 0,
                                       mSampleCounts.size() * sizeof(uint64_t), mapCallback);
    mMapStarted = true;
}

angle::Result OcclusionQueryResults::read(ContextWgpu *contextWgpu, bool wait, bool *outAvailable)
{
    if (!mBuffer)
    {
        // The sample counts are read already.
        *outAvailable = true;
        return angle::Result::Continue;
    }
    ASSERT(mMapStarted);

    const DawnProcTable *wgpu = GetProcs(contextWgpu);

    WGPUFutureWaitInfo waitInfo = WGPU_FUTURE_WAIT_INFO_INIT;
    waitInfo.future             = mMapFuture;
    WGPUWaitStatus status = wgpu->instanceWaitAny(contextWgpu->getInstance().get(), 1, &waitInfo,
                                                  wait ? UINT64_MAX : 0);
    if (!wait && status == WGPUWaitStatus_TimedOut)
    {
        *outAvailable = false;
        return angle::Result::Continue;
    }
    ANGLE_WGPU_TRY(contextWgpu, status);
    ASSERT(waitInfo.completed);

    const size_t size = mSampleCounts.size() * sizeof(uint64_t);
    const void *data  = wgpu->bufferGetMapState(mBuffer.get()) == WGPUBufferMapState_Mapped
                            ? wgpu->bufferGetConstMappedRange(mBuffer.get(), 0, size)
                            : nullptr;
    if (data == nullptr)
    {
        contextWgpu->handleWgpuError();
        return angle::Result::Stop;
    }
    ANGLE_UNSAFE_TODO(memcpy(mSampleCounts.data(), data, size));
    wgpu->bufferUnmap(mBuffer.get());
    mBuffer = nullptr;

    *outAvailable = true;
    return angle::Result::Continue;
}
}  // namespace webgpu

}  // namespace rx
