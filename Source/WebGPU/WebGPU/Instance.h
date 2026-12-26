/*
 * Copyright (c) 2021-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if !__has_feature(objc_arc)
#error This header requires ARC. Include it only from files compiled with -fobjc-arc.
#endif

#import <WebGPU/WebGPU.h>
#import <WebGPU/WebGPUCpp.h>
#import <atomic>
#import <wtf/Box.h>
#import <wtf/CompletionHandler.h>
#import <wtf/Condition.h>
#import <wtf/Deque.h>
#import <wtf/FastMalloc.h>
#import <wtf/HashMap.h>
#import <wtf/HashSet.h>
#import <wtf/Lock.h>
#import <wtf/MachSendRight.h>
#import <wtf/Ref.h>
#import <wtf/SwiftBridging.h>
#import <wtf/TZoneMalloc.h>
#import <wtf/ThreadSafeWeakPtr.h>
#import <wtf/ThreadSafetyAnalysis.h>
#import <wtf/WTFSemaphore.h>
#import <wtf/WeakObjCPtr.h>
#import <wtf/WeakPtr.h>


namespace WTF {
class MachSendRight;
}

namespace WebGPU::Metal {

class Adapter;
class CommandBuffer;
class Device;
class PresentationContext;
class Texture;

// Tracks live Metal buffer bytes allocated on behalf of a single WebContent process (keyed by
// webProcessID()), or a single Instance when there is no web process owner (e.g. C API callers).
class BufferMemoryTracker final : public ThreadSafeRefCountedAndCanMakeThreadSafeWeakPtr<BufferMemoryTracker> {
    WTF_MAKE_TZONE_ALLOCATED(BufferMemoryTracker);
public:
    static Ref<BufferMemoryTracker> forWebProcess(const std::optional<const MachSendRight>&);
    static Ref<BufferMemoryTracker> create();
    ~BufferMemoryTracker();

    bool tryAllocate(uint64_t size, uint64_t limit);
    void didAllocate(uint64_t size);
    void didFree(uint64_t size);

private:
    BufferMemoryTracker() = default;
    BufferMemoryTracker(MachSendRight&& webProcessID, uint64_t id)
        : m_webProcessID(WTF::move(webProcessID))
        , m_id(id)
    {
    }

    const MachSendRight m_webProcessID;
    const uint64_t m_id { 0 };
    std::atomic<uint64_t> m_allocatedSize { 0 };
};

// https://gpuweb.github.io/gpuweb/#gpu
class Instance final : public WebGPU::Instance {
    WTF_MAKE_TZONE_ALLOCATED(Instance);
public:
    static Ref<Instance> create(WebGPU::InstanceDescriptor&&);
    static Ref<Instance> createInvalid()
    {
        return adoptRef(*new Instance());
    }

    virtual ~Instance();

    // The completion handlers run on Metal threads, or through the scheduleWork of the instance.
    WebGPU::DispatchEventsResult dispatchEvents(Seconds) final { return WebGPU::DispatchEventsResult::NotNeeded; }
    void requestAdapter(const WebGPU::RequestAdapterOptions&, CompletionHandler<void(RefPtr<WebGPU::Adapter>&&)>&&) final;
    RefPtr<WebGPU::PresentationContext> createPresentationContext(const WebGPU::PresentationContextDescriptor&) final;

    void setLabel(String&&) final { }
    bool isValid() const final { return m_isValid; }
    void destroy() final;
    void retainDevice(Device&, id<MTLCommandBuffer>);
    void retainCommandBuffer(CommandBuffer&, id<MTLCommandBuffer>);
    void releaseCompletedCommandBuffers();
    void waitForCommandBufferCompletions();

    // This can be called on a background thread.
    using WorkItem = Function<void()>;
    void scheduleWork(WorkItem&&);
    bool hasExternalWorkScheduler() const { return !!m_scheduleWork; }
    NODELETE const std::optional<const MachSendRight>& webProcessID() const;
    id<MTLDevice> device() const;
    Ref<BufferMemoryTracker> bufferMemoryTracker() const { return m_bufferMemoryTracker; }

    // Every asynchronous compile signals the semaphore once its Metal completion handler no longer
    // holds the instance. See callOnWebGPUThread().
    Box<Semaphore> didStartAsyncCompile()
    {
        ++m_startedAsyncCompileCount;
        return m_asyncCompileCompletions;
    }

private:
    Instance(Function<void(WorkItem&&)>&& scheduleWork, const WTF::MachSendRight* webProcessResourceOwner);
    explicit Instance();

    using CommandBufferContainer = Vector<WeakObjCPtr<id<MTLCommandBuffer>>>;
    HashMap<Ref<Device>, CommandBufferContainer> retainedDeviceInstances;
    Vector<std::pair<Ref<CommandBuffer>, WeakObjCPtr<id<MTLCommandBuffer>>>> m_retainedCommandBufferInstances;
    const std::optional<const MachSendRight> m_webProcessID;
    const Ref<BufferMemoryTracker> m_bufferMemoryTracker;
    // Null when the work runs on the thread that schedules it.
    const Function<void(WorkItem&&)> m_scheduleWork;
    const Box<Semaphore> m_asyncCompileCompletions { Box<Semaphore>::create(0) };
    // The asynchronous compiles started since destroy() last waited for them.
    uint64_t m_startedAsyncCompileCount { 0 };
    bool m_isValid { true };
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refInstance, derefInstance) SWIFT_PRIVATE_FILEID("WebGPU/Instance.swift");

// The instance that the Metal completion handler of an asynchronous compile holds. Instance::destroy()
// waits for every compile to signal that its handler no longer holds the instance, so the handler
// never releases the last reference to the instance on Metal's threads. It signals when it is
// destroyed, after it has released the instance, so a handler that is never called signals too.
class AsyncCompileInstance {
    WTF_MAKE_NONCOPYABLE(AsyncCompileInstance);
public:
    explicit AsyncCompileInstance(Instance& instance)
        : m_instance(&instance)
        , m_completions(instance.didStartAsyncCompile())
    {
    }

    AsyncCompileInstance(AsyncCompileInstance&&) = default;

    ~AsyncCompileInstance()
    {
        m_instance = nullptr;
        if (m_completions)
            m_completions->signal();
    }

    // The returned reference must be released before this is destroyed.
    RefPtr<Instance> take() { return std::exchange(m_instance, nullptr); }

private:
    RefPtr<Instance> m_instance;
    Box<Semaphore> m_completions;
};

} // namespace WebGPU::Metal

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refInstance(WebGPU::Metal::Instance* obj)
{
    obj->ref();
}

inline void derefInstance(WebGPU::Metal::Instance* obj)
{
    obj->deref();
}
#endif
