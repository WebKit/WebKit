//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//
// QueryWgpu.h:
//    Defines the class interface for QueryWgpu, implementing QueryImpl.
//

#ifndef LIBANGLE_RENDERER_WGPU_QUERYWGPU_H_
#define LIBANGLE_RENDERER_WGPU_QUERYWGPU_H_

#include <webgpu/webgpu.h>

#include <memory>
#include <vector>

#include "libANGLE/renderer/QueryImpl.h"
#include "libANGLE/renderer/wgpu/wgpu_utils.h"

namespace rx
{
class ContextWgpu;

namespace webgpu
{
// The sample counts of the occlusion queries of one render pass, read back from the GPU. The GL
// queries that have an occlusion query in the render pass share it.
class OcclusionQueryResults : angle::NonCopyable
{
  public:
    // Records the commands that copy the sample counts of the render pass from the buffer that
    // they are resolved into. The render pass has |queryCount| occlusion queries.
    void recordCopy(ContextWgpu *contextWgpu,
                    const CommandEncoderHandle &commandEncoder,
                    const BufferHandle &resolveBuffer,
                    uint32_t queryCount);

    // Starts the read back. The commands that copy the sample counts must have been submitted.
    void map(ContextWgpu *contextWgpu);
    // Waits for the read back when |wait| is true, and polls it otherwise.
    angle::Result read(ContextWgpu *contextWgpu, bool wait, bool *outAvailable);

    uint64_t getSampleCount(uint32_t queryIndex) const
    {
        ASSERT(!mBuffer);
        // There are no sample counts when the render pass failed to end.
        return queryIndex < mSampleCounts.size() ? mSampleCounts[queryIndex] : 0;
    }

  private:
    // Released when the sample counts are read.
    BufferHandle mBuffer;
    WGPUFuture mMapFuture = {};
    bool mMapStarted      = false;
    std::vector<uint64_t> mSampleCounts;
};
}  // namespace webgpu

// A GL occlusion query has one WebGPU occlusion query in each render pass that has draw calls while
// it is active, and its result is whether any of them counted samples. ContextWgpu begins and
// resolves the WebGPU occlusion queries.
//
// Transform feedback is not supported, so no primitives are written. The other query types fail.
class QueryWgpu : public QueryImpl
{
  public:
    QueryWgpu(gl::QueryType type);
    ~QueryWgpu() override;

    angle::Result begin(const gl::Context *context) override;
    angle::Result end(const gl::Context *context) override;
    angle::Result queryCounter(const gl::Context *context) override;
    angle::Result getResult(const gl::Context *context, GLint *params) override;
    angle::Result getResult(const gl::Context *context, GLuint *params) override;
    angle::Result getResult(const gl::Context *context, GLint64 *params) override;
    angle::Result getResult(const gl::Context *context, GLuint64 *params) override;
    angle::Result isResultAvailable(const gl::Context *context, bool *available) override;

    // Adds the WebGPU occlusion query of this query in the current render pass.
    void addRenderPassResult(ContextWgpu *contextWgpu,
                             std::shared_ptr<webgpu::OcclusionQueryResults> results,
                             uint32_t queryIndex);

  private:
    struct RenderPassResult
    {
        std::shared_ptr<webgpu::OcclusionQueryResults> results;
        uint32_t queryIndex;
    };

    // Reads the render pass results back, and combines them into mResult when they are all
    // available. Waits for them when |wait| is true, and polls them otherwise.
    angle::Result readRenderPassResults(ContextWgpu *contextWgpu, bool wait, bool *outAvailable);

    template <typename T>
    angle::Result getResultImpl(const gl::Context *context, T *params);

    std::vector<RenderPassResult> mRenderPassResults;
    // The serial of the submission that has the commands that resolve mRenderPassResults.
    uint64_t mRenderPassResultsSubmitSerial = 0;
    uint64_t mResult                        = 0;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_WGPU_QUERYWGPU_H_
