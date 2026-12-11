//
// Copyright 2024 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

#ifndef LIBANGLE_RENDERER_WGPU_WGPU_UTILS_H_
#define LIBANGLE_RENDERER_WGPU_WGPU_UTILS_H_

#include <dawn/dawn_proc_table.h>
#include <stdint.h>
#include <webgpu/webgpu.h>
#include <atomic>
#include <climits>
#include <unordered_map>

#include "common/span.h"
#include "libANGLE/Caps.h"
#include "libANGLE/Error.h"
#include "libANGLE/angletypes.h"

#define ANGLE_WGPU_TRY(context, command)                                \
    do                                                                  \
    {                                                                   \
        auto ANGLE_LOCAL_VAR = command;                                 \
        if (ANGLE_UNLIKELY(::rx::webgpu::IsWgpuError(ANGLE_LOCAL_VAR))) \
        {                                                               \
            (context)->handleWgpuError();                               \
            return angle::Result::Stop;                                 \
        }                                                               \
    } while (0)

#define ANGLE_WGPU_BEGIN_DEBUG_ERROR_SCOPE(context)                            \
    ::rx::webgpu::DebugErrorScope(context->getProcs(), context->getInstance(), \
                                  context->getDevice(), WGPUErrorFilter_Validation)
#define ANGLE_WGPU_END_DEBUG_ERROR_SCOPE(context, scope) \
    ANGLE_TRY(scope.PopScope(context, __FILE__, ANGLE_FUNCTION, __LINE__))

#define ANGLE_WGPU_SCOPED_DEBUG_TRY(context, command)                                            \
    do                                                                                           \
    {                                                                                            \
        ::rx::webgpu::DebugErrorScope _errorScope = ANGLE_WGPU_BEGIN_DEBUG_ERROR_SCOPE(context); \
        (command);                                                                               \
        ANGLE_WGPU_END_DEBUG_ERROR_SCOPE(context, _errorScope);                                  \
    } while (0)

#define ANGLE_GL_OBJECTS_X(PROC) \
    PROC(Buffer)                 \
    PROC(Context)                \
    PROC(Framebuffer)            \
    PROC(Query)                  \
    PROC(Program)                \
    PROC(ProgramExecutable)      \
    PROC(Renderbuffer)           \
    PROC(Sampler)                \
    PROC(Texture)                \
    PROC(TransformFeedback)      \
    PROC(VertexArray)

#define ANGLE_EGL_OBJECTS_X(PROC) \
    PROC(Display)                 \
    PROC(ExternalImageSibling)    \
    PROC(Image)                   \
    PROC(Surface)                 \
    PROC(Sync)

#define ANGLE_WGPU_OBJECTS_X(PROC)                 \
    PROC(Adapter, adapter)                         \
    PROC(BindGroup, bindGroup)                     \
    PROC(BindGroupLayout, bindGroupLayout)         \
    PROC(Buffer, buffer)                           \
    PROC(CommandBuffer, commandBuffer)             \
    PROC(CommandEncoder, commandEncoder)           \
    PROC(ComputePassEncoder, computePassEncoder)   \
    PROC(ComputePipeline, computePipeline)         \
    PROC(Device, device)                           \
    PROC(ExternalTexture, externalTexture)         \
    PROC(Instance, instance)                       \
    PROC(PipelineLayout, pipelineLayout)           \
    PROC(QuerySet, querySet)                       \
    PROC(Queue, queue)                             \
    PROC(RenderBundle, renderBundle)               \
    PROC(RenderBundleEncoder, renderBundleEncoder) \
    PROC(RenderPassEncoder, renderPassEncoder)     \
    PROC(RenderPipeline, renderPipeline)           \
    PROC(Sampler, sampler)                         \
    PROC(ShaderModule, shaderModule)               \
    PROC(SharedBufferMemory, sharedBufferMemory)   \
    PROC(SharedFence, sharedFence)                 \
    PROC(SharedTextureMemory, sharedTextureMemory) \
    PROC(Surface, surface)                         \
    PROC(Texture, texture)                         \
    PROC(TextureView, textureView)

namespace gl
{
#define ANGLE_PRE_DECLARE_GL_OBJECT(OBJ) class OBJ;
ANGLE_GL_OBJECTS_X(ANGLE_PRE_DECLARE_GL_OBJECT)
}  // namespace gl

namespace egl
{
#define ANGLE_PRE_DECLARE_EGL_OBJECT(OBJ) class OBJ;
ANGLE_EGL_OBJECTS_X(ANGLE_PRE_DECLARE_EGL_OBJECT)
}  // namespace egl

namespace angle
{
struct FeaturesWgpu;
}

namespace rx
{

class ContextWgpu;
class DisplayWgpu;

#define ANGLE_PRE_DECLARE_WGPU_OBJECT(OBJ) class OBJ##Wgpu;

ANGLE_GL_OBJECTS_X(ANGLE_PRE_DECLARE_WGPU_OBJECT)
ANGLE_EGL_OBJECTS_X(ANGLE_PRE_DECLARE_WGPU_OBJECT)

namespace webgpu
{
#define ANGLE_DECLARE_WGPU_HANDLE_REF_FUNCS(OBJ, obj)                           \
    inline void AddRefWGPUCHandle(const DawnProcTable *wgpu, WGPU##OBJ handle)  \
    {                                                                           \
        if (handle)                                                             \
        {                                                                       \
            ASSERT(wgpu != nullptr);                                            \
            wgpu->obj##AddRef(handle);                                          \
        }                                                                       \
    }                                                                           \
                                                                                \
    inline void ReleaseWGPUCHandle(const DawnProcTable *wgpu, WGPU##OBJ handle) \
    {                                                                           \
        if (handle)                                                             \
        {                                                                       \
            ASSERT(wgpu != nullptr);                                            \
            wgpu->obj##Release(handle);                                         \
        }                                                                       \
    }

ANGLE_WGPU_OBJECTS_X(ANGLE_DECLARE_WGPU_HANDLE_REF_FUNCS)
#undef ANGLE_DECLARE_WGPU_HANDLE_REF_FUNCS

template <typename CType>
class WrapperBase
{
  public:
    using ObjectType = CType;

    WrapperBase() = default;
    WrapperBase(const WrapperBase<CType> &other)
        : mProcTable(other.mProcTable), mHandle(other.mHandle)
    {
        AddRefWGPUCHandle(mProcTable, mHandle);
    }

    ~WrapperBase() { ReleaseWGPUCHandle(mProcTable, mHandle); }

    WrapperBase<CType> &operator=(const WrapperBase<CType> &other)
    {
        if (&other != this)
        {
            ReleaseWGPUCHandle(mProcTable, mHandle);
            mProcTable = other.mProcTable;
            mHandle    = other.mHandle;
            AddRefWGPUCHandle(mProcTable, mHandle);
        }
        return *this;
    }

    WrapperBase(WrapperBase<CType> &&other)
    {
        mProcTable       = other.mProcTable;
        mHandle          = other.mHandle;
        other.mProcTable = nullptr;
        other.mHandle    = nullptr;
    }

    WrapperBase &operator=(WrapperBase<CType> &&other)
    {
        if (&other != this)
        {
            ReleaseWGPUCHandle(mProcTable, mHandle);
            mProcTable       = other.mProcTable;
            mHandle          = other.mHandle;
            other.mProcTable = nullptr;
            other.mHandle    = nullptr;
        }
        return *this;
    }

    WrapperBase(std::nullptr_t) {}

    WrapperBase &operator=(std::nullptr_t)
    {
        ReleaseWGPUCHandle(mProcTable, mHandle);
        mProcTable = nullptr;
        mHandle    = nullptr;
        return *this;
    }

    bool operator==(const WrapperBase<CType> &other) const { return mHandle == other.mHandle; }

    bool operator!=(const WrapperBase<CType> &other) const { return !(*this == other); }

    bool operator==(std::nullptr_t) const { return mHandle == nullptr; }

    bool operator!=(std::nullptr_t) const { return mHandle != nullptr; }

    explicit operator bool() const { return mHandle != nullptr; }

    const CType &get() const { return mHandle; }

    static WrapperBase<CType> Acquire(const DawnProcTable *procTable, CType handle)
    {
        WrapperBase<CType> result;
        result.mHandle    = handle;
        result.mProcTable = procTable;
        return result;
    }

    size_t hash() const
    {
        std::hash<CType> hasher;
        return hasher(mHandle);
    }

  private:
    const DawnProcTable *mProcTable = nullptr;
    CType mHandle                   = nullptr;
};

#define ANGLE_DECLARE_WGPU_OBJECT_WRAPPER(OBJ, obj) using OBJ##Handle = WrapperBase<WGPU##OBJ>;

ANGLE_WGPU_OBJECTS_X(ANGLE_DECLARE_WGPU_OBJECT_WRAPPER)
#undef ANGLE_DECLARE_WGPU_OBJECT_WRAPPER

// A range of a buffer. Holds a reference to the buffer.
class BufferSlice
{
  public:
    BufferSlice()                               = default;
    BufferSlice(const BufferSlice &)            = default;
    BufferSlice(BufferSlice &&)                 = default;
    BufferSlice &operator=(const BufferSlice &) = default;
    BufferSlice &operator=(BufferSlice &&)      = default;

    // Slice of the whole buffer.
    inline BufferSlice(const DawnProcTable *wgpu, const BufferHandle &buffer);

    bool empty() const { return mSize == 0; }
    const BufferHandle &buffer() const { return mBuffer; }
    uint64_t size() const { return mSize; }
    uint64_t offset() const { return mOffset; }

    inline BufferSlice subslice(uint64_t offset, uint64_t size) const;
    inline BufferSlice subslice(uint64_t offset) const;

  private:
    inline BufferSlice(const BufferHandle &buffer, uint64_t offset, uint64_t size);

    BufferHandle mBuffer;
    uint64_t mSize   = 0;
    uint64_t mOffset = 0;
};

inline BufferSlice::BufferSlice(const DawnProcTable *wgpu, const BufferHandle &buffer)
    : mBuffer(buffer), mSize(buffer ? wgpu->bufferGetSize(buffer.get()) : 0), mOffset(0)
{}

inline BufferSlice::BufferSlice(const BufferHandle &buffer, uint64_t offset, uint64_t size)
    : mBuffer(buffer), mSize(size), mOffset(offset)
{}

inline BufferSlice BufferSlice::subslice(uint64_t offset, uint64_t size) const
{
    RELEASE_ASSERT(offset <= mSize && size <= mSize - offset);
    return BufferSlice(mBuffer, mOffset + offset, size);
}

inline BufferSlice BufferSlice::subslice(uint64_t offset) const
{
    RELEASE_ASSERT(offset <= mSize);
    return BufferSlice(mBuffer, mOffset + offset, mSize - offset);
}

// Records a copy of `src` to `dst`. The slices must be of the same size.
void CopyBufferToBuffer(const DawnProcTable *wgpu,
                        const CommandEncoderHandle &encoder,
                        const BufferSlice &src,
                        const BufferSlice &dst);

template <typename T>
struct ImplTypeHelper;

#define ANGLE_IMPL_TYPE_HELPER(frontendNamespace, OBJ) \
    template <>                                        \
    struct ImplTypeHelper<frontendNamespace::OBJ>      \
    {                                                  \
        using ImplType = rx::OBJ##Wgpu;                \
    };
#define ANGLE_IMPL_TYPE_HELPER_GL(OBJ) ANGLE_IMPL_TYPE_HELPER(gl, OBJ)
#define ANGLE_IMPL_TYPE_HELPER_EGL(OBJ) ANGLE_IMPL_TYPE_HELPER(egl, OBJ)

ANGLE_GL_OBJECTS_X(ANGLE_IMPL_TYPE_HELPER_GL)
ANGLE_EGL_OBJECTS_X(ANGLE_IMPL_TYPE_HELPER_EGL)

#undef ANGLE_IMPL_TYPE_HELPER_GL
#undef ANGLE_IMPL_TYPE_HELPER_EGL

template <typename T>
using GetImplType = typename ImplTypeHelper<T>::ImplType;

template <typename T>
GetImplType<T> *GetImpl(const T *glObject)
{
    return GetImplAs<GetImplType<T>>(glObject);
}

// WebGPU image level index.
using LevelIndex = gl::LevelIndexWrapper<uint32_t>;

// Captures the WebGPU errors of errorType between the construction and PopScope(). PopScope()
// records a captured out-of-memory error as GL_OUT_OF_MEMORY, and other errors as
// GL_INVALID_OPERATION.
class ErrorScope : public angle::NonCopyable
{
  public:
    ErrorScope(const DawnProcTable *procTable,
               webgpu::InstanceHandle instance,
               webgpu::DeviceHandle device,
               WGPUErrorFilter errorType);
    ~ErrorScope();

    angle::Result PopScope(ContextWgpu *context,
                           const char *file,
                           const char *function,
                           unsigned int line);

  private:
    const DawnProcTable *mProcTable = nullptr;
    webgpu::InstanceHandle mInstance;
    webgpu::DeviceHandle mDevice;
    bool mActive = false;
};

class NoOpErrorScope : public angle::NonCopyable
{
  public:
    NoOpErrorScope(const DawnProcTable *procTable,
                   webgpu::InstanceHandle instance,
                   webgpu::DeviceHandle device,
                   WGPUErrorFilter errorType)
    {}
    ~NoOpErrorScope() {}

    angle::Result PopScope(ContextWgpu *context,
                           const char *file,
                           const char *function,
                           unsigned int line)
    {
        return angle::Result::Continue;
    }
};

#if defined(ANGLE_ENABLE_ASSERTS)
using DebugErrorScope = ErrorScope;
#else
using DebugErrorScope = NoOpErrorScope;
#endif

enum class RenderPassClosureReason
{
    NewRenderPass,
    FramebufferBindingChange,
    FramebufferInternalChange,
    GLFlush,
    GLFinish,
    EGLSwapBuffers,
    GLReadPixels,
    IndexRangeReadback,
    VertexArrayStreaming,
    VertexArrayLineLoop,
    CopyBufferToTexture,
    CopyTextureToTexture,
    CopyImage,
    ClearWithDraw,
    OcclusionQueryBegin,
    OcclusionQueryResult,
    BufferUpdate,
    BufferCopy,
    BufferReadback,
    StagedClear,

    InvalidEnum,
    EnumCount = InvalidEnum,
};

struct ClearValues
{
    gl::ColorF clearColor;
    float depthValue;
    uint32_t stencilValue;
};

struct PackedRenderPassColorAttachment
{
    TextureViewHandle view;
    // The single-sampled view that the multisampled view resolves into at the end of the pass.
    TextureViewHandle resolveTarget;
    uint32_t depthSlice = WGPU_DEPTH_SLICE_UNDEFINED;
    WGPULoadOp loadOp   = WGPULoadOp_Undefined;
    WGPUStoreOp storeOp = WGPUStoreOp_Undefined;
    gl::ColorF clearValue;
};

bool operator==(const PackedRenderPassColorAttachment &a, const PackedRenderPassColorAttachment &b);

struct PackedRenderPassDepthStencilAttachment
{
    TextureViewHandle view;
    WGPULoadOp depthLoadOp     = WGPULoadOp_Undefined;
    WGPUStoreOp depthStoreOp   = WGPUStoreOp_Undefined;
    bool depthReadOnly         = false;
    float depthClearValue      = NAN;
    WGPULoadOp stencilLoadOp   = WGPULoadOp_Undefined;
    WGPUStoreOp stencilStoreOp = WGPUStoreOp_Undefined;
    bool stencilReadOnly       = false;
    uint32_t stencilClearValue = 0;
};

bool operator==(const PackedRenderPassDepthStencilAttachment &a,
                const PackedRenderPassDepthStencilAttachment &b);

struct PackedRenderPassDescriptor
{
    angle::FixedVector<PackedRenderPassColorAttachment, gl::IMPLEMENTATION_MAX_DRAW_BUFFERS>
        colorAttachments;
    std::optional<PackedRenderPassDepthStencilAttachment> depthStencilAttachment;
};

bool operator==(const PackedRenderPassDescriptor &a, const PackedRenderPassDescriptor &b);
bool operator!=(const PackedRenderPassDescriptor &a, const PackedRenderPassDescriptor &b);

// Whether the render passes have the same attachments, with the same store operations and read-only
// aspects. Their load operations and clear values may differ.
bool HaveSameAttachments(const PackedRenderPassDescriptor &a, const PackedRenderPassDescriptor &b);
// Whether a render pass loads and stores all its attachments, so that without commands it does
// nothing.
bool IsLoadStoreOnlyRenderPass(const PackedRenderPassDescriptor &desc);

// The occlusion query set is optional: the occlusion queries of the render pass write to it.
RenderPassEncoderHandle CreateRenderPass(const DawnProcTable *wgpu,
                                         webgpu::CommandEncoderHandle commandEncoder,
                                         const webgpu::PackedRenderPassDescriptor &desc,
                                         const webgpu::QuerySetHandle &occlusionQuerySet);

// The numbers of the WebGPU objects that the backend creates and of the operations that it records,
// which GL_AMD_performance_monitor reports in the counter group "webgpu". They count those of all
// the contexts of the process, since its start.
#define ANGLE_WGPU_PERF_COUNTERS_X(FN) \
    FN(bindGroups)                     \
    FN(bufferWrites)                   \
    FN(buffers)                        \
    FN(renderPasses)                   \
    FN(samplers)                       \
    FN(submits)                        \
    FN(textureViews)

struct PerfCounters
{
#define ANGLE_DECLARE_WGPU_PERF_COUNTER(COUNTER) std::atomic<uint64_t> COUNTER{0};
    ANGLE_WGPU_PERF_COUNTERS_X(ANGLE_DECLARE_WGPU_PERF_COUNTER)
#undef ANGLE_DECLARE_WGPU_PERF_COUNTER
};

PerfCounters &GetPerfCounters();

// Suballocates the data that the commands of a submission read from a few large buffers, so that
// data that changes from draw to draw, such as the default uniforms, or the data of the uploads to
// textures, doesn't need a buffer of its own. The data of an allocation is written with a queue
// write, which happens before the submission of the commands: with WriteMode::OnFlush, the data of
// the allocations stays in memory until flush() writes it with a queue write for each buffer, and
// with WriteMode::Immediate, the user of the pool writes the data of each allocation. The next
// submission reuses the regions of the buffers: a queue write happens after the submissions before
// it, so it doesn't change the data that they read.
class BufferPool : angle::NonCopyable
{
  public:
    enum class WriteMode
    {
        OnFlush,
        Immediate,
    };
    // The buffers have the usages |usage| and CopyDst. |blockSize| is the size of the buffers that
    // the allocations of up to that size share.
    BufferPool(WGPUBufferUsage usage, size_t blockSize, WriteMode writeMode);
    ~BufferPool();

    struct Allocation
    {
        BufferHandle buffer;
        // Identifies the buffer among the buffers of all the pools. Another buffer can have the
        // address of the WGPUBuffer after it is released.
        uint64_t bufferSerial = 0;
        uint64_t offset       = 0;
        // The data of the allocation, which flush() writes to the buffer. Empty with
        // WriteMode::Immediate.
        angle::Span<uint8_t> data;
    };
    // Allocates |size| bytes at an offset that is a multiple of |alignment|, a power of two.
    // Returns false if the buffer of the allocation can't be created.
    bool allocate(const DawnProcTable *wgpu,
                  const DeviceHandle &device,
                  size_t size,
                  size_t alignment,
                  Allocation *allocationOut);
    // Writes the data of the allocations to the buffers with WriteMode::OnFlush, for the submission
    // that follows. The allocations after this are for the next submission.
    void flush(const DawnProcTable *wgpu, const QueueHandle &queue);
    // Identifies the submission that the allocations are for, among the submissions of all the
    // pools.
    uint64_t getSubmissionSerial() const { return mSubmissionSerial; }
    void destroy();

  private:
    struct Block
    {
        BufferHandle buffer;
        uint64_t serial = 0;
        size_t size     = 0;
        size_t usedSize = 0;
        // The data of the allocations with WriteMode::OnFlush.
        std::vector<uint8_t> data;
    };

    WGPUBufferUsage mUsage;
    size_t mBlockSize;
    WriteMode mWriteMode;
    std::vector<Block> mBlocks;
    // The blocks before this one have no room for the allocations.
    size_t mCurrentBlock = 0;
    uint64_t mSubmissionSerial;
};

// The samplers of the sampler descriptors. A sampler is immutable, so the bind groups of the same
// sampler state share one instead of creating one each.
class SamplerCache : angle::NonCopyable
{
  public:
    SamplerCache();
    ~SamplerCache();

    // The sampler of |desc|, whose chained structs and label are not used.
    SamplerHandle getSampler(const DawnProcTable *wgpu,
                             const DeviceHandle &device,
                             const WGPUSamplerDescriptor &desc);
    void clear() { mSamplers.clear(); }

  private:
    // The fields of WGPUSamplerDescriptor that a sampler depends on, without padding, so that the
    // keys are hashed and compared as bytes.
    struct Key
    {
        WGPUAddressMode addressModeU;
        WGPUAddressMode addressModeV;
        WGPUAddressMode addressModeW;
        WGPUFilterMode magFilter;
        WGPUFilterMode minFilter;
        WGPUMipmapFilterMode mipmapFilter;
        float lodMinClamp;
        float lodMaxClamp;
        WGPUCompareFunction compare;
        uint32_t maxAnisotropy;

        bool operator==(const Key &other) const;
    };
    struct KeyHash
    {
        size_t operator()(const Key &key) const;
    };
    std::unordered_map<Key, SamplerHandle, KeyHash> mSamplers;
};

void GenerateCaps(const WGPULimits &limitWgpu,
                  bool float32Filterable,
                  gl::Caps *glCaps,
                  gl::TextureCapsMap *glTextureCapsMap,
                  gl::Extensions *glExtensions,
                  gl::Limitations *glLimitations,
                  egl::Caps *eglCaps,
                  egl::DisplayExtensions *eglExtensions,
                  gl::Version *maxSupportedESVersion);

DisplayWgpu *GetDisplay(const gl::Context *context);
const DawnProcTable *GetProcs(const gl::Context *context);
const DawnProcTable *GetProcs(const ContextWgpu *context);
const angle::FeaturesWgpu &GetFeatures(const gl::Context *context);
const angle::FeaturesWgpu &GetFeatures(const ContextWgpu *context);
webgpu::DeviceHandle GetDevice(const gl::Context *context);
webgpu::InstanceHandle GetInstance(const gl::Context *context);
PackedRenderPassColorAttachment CreateNewClearColorAttachment(const gl::ColorF &clearValue,
                                                              uint32_t depthSlice,
                                                              TextureViewHandle textureView);
PackedRenderPassDepthStencilAttachment CreateNewClearDepthStencilAttachment(
    float depthClearValue,
    uint32_t stencilClearValue,
    TextureViewHandle textureView,
    bool hasDepthValue   = false,
    bool hasStencilValue = false);
PackedRenderPassDepthStencilAttachment CreateNewDepthStencilAttachment(
    TextureViewHandle textureView,
    bool hasDepthValue   = false,
    bool hasStencilValue = false);

bool IsWgpuError(WGPUWaitStatus waitStatus);
bool IsWgpuError(WGPUMapAsyncStatus mapAsyncStatus);
bool IsWgpuError(WGPURequestAdapterStatus requestAdapterStatus);
bool IsWgpuError(WGPURequestDeviceStatus requestDeviceStatus);

bool IsStripPrimitiveTopology(WGPUPrimitiveTopology topology);

// Whether WebGPU can resolve multisampled textures of the format in a render pass, without the
// optional features, which the backend doesn't request.
bool IsResolveSupported(WGPUTextureFormat format);

// Required alignments for buffer sizes and mapping
constexpr size_t kBufferSizeAlignment         = 4;
constexpr size_t kBufferCopyToBufferAlignment = 4;
constexpr size_t kBufferMapSizeAlignment   = kBufferSizeAlignment;
constexpr size_t kBufferMapOffsetAlignment = 8;

// Required alignments for texture row uploads
constexpr size_t kTextureRowSizeAlignment = 256;

// Structs in WGPU's uniform address space are always aligned to 16. I.e. RequiredAlignOf(struct S,
// uniform) = roundUp(16, AlignOf(S)) and AlignOf(S) is at most 16.
constexpr size_t kUniformStructAlignment = 16;

// min and max LOD clamp values.
constexpr float kWGPUMinLod = 0.0;
constexpr float kWGPUMaxLod = 32.0;

}  // namespace webgpu

namespace wgpu_gl
{
gl::LevelIndex GetLevelIndex(webgpu::LevelIndex levelWgpu, gl::LevelIndex baseLevel);
gl::Extents GetExtents(WGPUExtent3D wgpuExtent);
}  // namespace wgpu_gl

namespace gl_wgpu
{
webgpu::LevelIndex getLevelIndex(gl::LevelIndex levelGl, gl::LevelIndex baseLevel);
WGPUTextureViewDimension GetWgpuTextureViewDimension(gl::TextureType textureType);
WGPUTextureDimension GetWgpuTextureDimension(gl::TextureType glTextureType);
WGPUExtent3D GetExtent3D(const gl::Extents &glExtent);

WGPUPrimitiveTopology GetPrimitiveTopology(gl::PrimitiveMode mode);

WGPUIndexFormat GetIndexFormat(gl::DrawElementsType drawElementsTYpe);
WGPUFrontFace GetFrontFace(GLenum frontFace);
WGPUCullMode GetCullMode(gl::CullFaceMode mode, bool cullFaceEnabled);
WGPUColorWriteMask GetColorWriteMask(bool r, bool g, bool b, bool a);

WGPUBlendFactor GetBlendFactor(gl::BlendFactorType blendFactor);
WGPUBlendOperation GetBlendEquation(gl::BlendEquationType blendEquation);

WGPUCompareFunction GetCompareFunc(const GLenum glCompareFunc, bool testEnabled);
WGPUTextureSampleType GetTextureSampleType(gl::SamplerFormat samplerFormat);
WGPUStencilOperation GetStencilOp(const GLenum glStencilOp);
WGPUFilterMode GetFilter(const GLenum filter);
WGPUMipmapFilterMode GetSamplerMipmapMode(const GLenum filter);
WGPUAddressMode GetSamplerAddressMode(const GLenum wrap);

WGPUSamplerDescriptor GetWgpuSamplerDesc(const gl::SamplerState *samplerState);

uint32_t GetFirstIndexForDrawCall(gl::DrawElementsType indexType, const void *indices);
}  // namespace gl_wgpu

// Number of reserved binding slots to implement the default uniform block
constexpr uint32_t kReservedPerStageDefaultUniformSlotCount = 0;

}  // namespace rx

namespace std
{
template <typename CType>
struct hash<rx::webgpu::WrapperBase<CType>>
{
    size_t operator()(const rx::webgpu::WrapperBase<CType> &obj) const { return obj.hash(); }
};
}  // namespace std

#endif  // LIBANGLE_RENDERER_WGPU_WGPU_UTILS_H_
