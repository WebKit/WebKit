//
// Copyright 2002 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

// Display.h: Defines the egl::Display class, representing the abstract
// display on which graphics are drawn. Implements EGLDisplay.
// [EGL 1.4] section 2.1.2 page 3.

#ifndef LIBANGLE_DISPLAY_H_
#define LIBANGLE_DISPLAY_H_

#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include "common/SimpleMutex.h"
#include "common/WorkerThread.h"
#include "common/platform.h"
#include "common/span.h"
#include "libANGLE/AttributeMap.h"
#include "libANGLE/BlobCache.h"
#include "libANGLE/Caps.h"
#include "libANGLE/Config.h"
#include "libANGLE/Context.h"
#include "libANGLE/Debug.h"
#include "libANGLE/Error.h"
#include "libANGLE/HandleAllocator.h"
#include "libANGLE/Image.h"
#include "libANGLE/MemoryProgramCache.h"
#include "libANGLE/MemoryShaderCache.h"
#include "libANGLE/Observer.h"
#include "libANGLE/ShareGroup.h"
#include "libANGLE/Stream.h"
#include "libANGLE/Surface.h"
#include "libANGLE/Version.h"
#include "platform/Feature.h"
#include "platform/autogen/FrontendFeatures_autogen.h"

namespace angle
{
class FrameCaptureShared;
}  // namespace angle

namespace gl
{
class Context;
class TextureManager;
class SemaphoreManager;
}  // namespace gl

namespace rx
{
class ThreadSafeDisplayImpl;
class DisplayImpl;
class EGLImplFactory;
}  // namespace rx

namespace egl
{
class Device;
class Image;
class Stream;
class Surface;
class Sync;
class ScopedSyncRef;
class Thread;
class ThreadSafeDisplay;

template <typename DisplayT>
class ScopedDisplayRefT;
using ScopedDisplayRef           = ScopedDisplayRefT<Display>;
using ScopedThreadSafeDisplayRef = ScopedDisplayRefT<ThreadSafeDisplay>;

class ScopedDisplayMutexLock;

template <typename DisplayT>
class ScopedDisplayLockAndRefT;
using ScopedDisplayLockAndRef = ScopedDisplayLockAndRefT<Display>;

using ThreadSet = angle::HashSet<Thread *>;

// Size of a Vulkan device or driver UUID, matching VK_UUID_SIZE.  Spelled out
// here because this header must not depend on the Vulkan headers.
constexpr size_t kVulkanUUIDSize = 16;
using VulkanUUID                 = std::array<uint8_t, kVulkanUUIDSize>;

struct DisplayState final : private angle::NonCopyable
{
    DisplayState(EGLNativeDisplayType nativeDisplayId);
    ~DisplayState();

    void notifyDeviceLost() const;

    std::atomic<EGLLabelKHR> label;
    ContextMap contextMap;
    SurfaceMap surfaceMap;
    ImageMap imageMap;
    angle::FeatureOverrides featureOverrides;
    EGLNativeDisplayType displayId;

    // EGL_PLATFORM_ANGLE_VULKAN_DEVICE_UUID_ANGLE and
    // EGL_PLATFORM_ANGLE_VULKAN_DRIVER_UUID_ANGLE name caller-owned buffers
    // that EGL does not require to outlive eglGetPlatformDisplay, so their
    // bytes are copied here while that call is still running.  Unset means the
    // attribute was absent, which is not the same as an all-zero UUID.
    std::optional<VulkanUUID> vulkanDeviceUUID;
    std::optional<VulkanUUID> vulkanDriverUUID;

    // Single-threaded and multithread pools for use by various parts of ANGLE, such as shader
    // compilation.  These pools are internally synchronized.
    std::shared_ptr<angle::WorkerThreadPool> singleThreadPool;
    std::shared_ptr<angle::WorkerThreadPool> multiThreadPool;

    // Written by the backend thread that detects device loss and read by any thread performing EGL
    // validation, with no lock in common: atomic is required to avoid a data race.  Relaxed
    // ordering is sufficient because the flag only ever goes false -> true via notifyDeviceLost()
    // for the lifetime of an initialized Display; the single false write is in Display::terminate()
    // and is ordered after waitUntilUnreferenced(), so it cannot be observed by an in-flight
    // reader.  A stale read is therefore always a stale false: the caller misses EGL_CONTEXT_LOST
    // on this call and sees it on the next one.  A lock would not help, since device loss is
    // detected asynchronously on another thread and the check is inherently racy regardless.
    mutable std::atomic<bool> deviceLost;
};

// Constant coded here as a reasonable limit.
constexpr EGLAttrib kProgramCacheSizeAbsoluteMax = 0x4000000;

using SyncMap = angle::HashMap<GLuint, Sync *>;

class [[nodiscard]] ScopedSyncMap final : angle::NonCopyable
{
  public:
    ScopedSyncMap(angle::SimpleMutex &mutex, const SyncMap &syncMap)
        : mLock(mutex), mSyncMap(syncMap)
    {}

    ScopedSyncMap(ScopedSyncMap &&other) noexcept
        : mLock(std::move(other.mLock)), mSyncMap(other.mSyncMap)
    {}

    SyncMap::const_iterator begin() const { return mSyncMap.begin(); }
    SyncMap::const_iterator end() const { return mSyncMap.end(); }
    bool empty() const { return mSyncMap.empty(); }
    size_t size() const { return mSyncMap.size(); }

  private:
    std::unique_lock<angle::SimpleMutex> mLock;
    const SyncMap &mSyncMap;
};

class SyncSet final : angle::NonCopyable
{
  public:
    SyncSet();
    ~SyncSet();

    Error createSync(const ThreadSafeDisplay *display,
                     const gl::Context *currentContext,
                     EGLenum type,
                     const AttributeMap &attribs,
                     Sync **outSync);

    // The returned ScopedSyncRef releases the sync through the display when it goes out of scope,
    // so a mutable display is required here.
    ScopedSyncRef getSync(ThreadSafeDisplay *display, SyncID syncID) const;

    Sync *removeSync(SyncID syncID);
    void releaseSync(const ThreadSafeDisplay *display, Sync *sync);

    void invalidateAllSyncs();
    void destroyAllInvalidSyncs(Display *display);
    void clearPools();

    ScopedSyncMap getSyncsForCapture() const { return ScopedSyncMap(mMutex, mSyncMap); }

  private:
    static constexpr size_t kMaxSyncPoolSizePerType = 32;
    using SyncPool = angle::FixedVector<std::unique_ptr<Sync>, kMaxSyncPoolSizePerType>;

    void releaseSyncImpl(const ThreadSafeDisplay *display, Sync *sync);

    mutable angle::SimpleMutex mMutex;
    SyncMap mSyncMap;
    SyncMap mInvalidSyncMap;
    std::map<EGLenum, SyncPool> mSyncPools;
    gl::HandleAllocator mHandleAllocator;
};

class ScratchBuffers final : angle::NonCopyable
{
  public:
    ScratchBuffers()  = default;
    ~ScratchBuffers() = default;

    angle::ScratchBuffer requestScratchBuffer();
    void returnScratchBuffer(angle::ScratchBuffer scratchBuffer);
    void tick();
    void clear();

  private:
    angle::SimpleMutex mMutex;
    std::vector<angle::ScratchBuffer> mScratchBuffers;
};

// These track the display references that the current thread holds, in builds with assertions, to
// check that a thread holds at most one (see ThreadSafeDisplay::addRef()).
#if defined(ANGLE_ENABLE_ASSERTS)
void AssertCurrentThreadNotHoldingDisplayRefCount();
void AssertCurrentThreadHoldingOneDisplayRefCount();
void IncrementCurrentThreadDisplayRefCount();
void DecrementCurrentThreadDisplayRefCount();
#else
inline void AssertCurrentThreadNotHoldingDisplayRefCount() {}
inline void AssertCurrentThreadHoldingOneDisplayRefCount() {}
inline void IncrementCurrentThreadDisplayRefCount() {}
inline void DecrementCurrentThreadDisplayRefCount() {}
#endif

class DisplayInitKey;

// Wrapper for ThreadSafeDisplay members that may only be modified in Display::initialize() (and
// reset in Display::terminate() and Display::~Display()), enforcing constness at compile time
// everywhere else.
template <typename T>
class DisplayInitOnly final : angle::NonCopyable
{
  public:
    DisplayInitOnly() = default;
    explicit DisplayInitOnly(T value) : mValue(std::move(value)) {}
    ~DisplayInitOnly() = default;

    const T &get() const { return mValue; }
    const T &operator*() const { return mValue; }
    const T *operator->() const { return &mValue; }

    T &getMutable(const DisplayInitKey &) { return mValue; }
    template <typename U>
    void set(const DisplayInitKey &, U &&value)
    {
        mValue = std::forward<U>(value);
    }
    void reset(const DisplayInitKey &) { mValue = T{}; }

  private:
    T mValue{};
};

class DisplayDynamicStringKey;

// Wrapper for ThreadSafeDisplay string members that are initialized in Display::initialize() and
// may be updated concurrently (e.g., on GPU switch) while read locklessly via ThreadSafeDisplay.
// All previously published strings remain alive in mStrings until destruction, so const char *
// pointers returned by eglQueryString() never dangle across updates.
class DisplayDynamicString final : angle::NonCopyable
{
  public:
    DisplayDynamicString()  = default;
    ~DisplayDynamicString() = default;

    const std::string &get() const
    {
        const std::string *str = mCurrent.load(std::memory_order_acquire);
        ASSERT(str != nullptr);
        return *str;
    }

    void set(const DisplayDynamicStringKey &, std::string value)
    {
        std::lock_guard<angle::SimpleMutex> lock(mWriteMutex);
        const auto it = mStrings.insert(std::move(value)).first;
        mCurrent.store(&*it, std::memory_order_release);
    }

  private:
    angle::SimpleMutex mWriteMutex;
    std::set<std::string> mStrings;
    std::atomic<const std::string *> mCurrent{nullptr};
};

// Access to this class is thread safe, i.e. can be called from multiple threads without holding the
// display's mutex lock.
class ThreadSafeDisplay : public LabeledObject, public angle::NonCopyable
{
  public:
    ThreadSafeDisplay(EGLNativeDisplayType displayId, Device *eglDevice)
        : mState(displayId),
          mThreadSafeImpl(nullptr),
          mDevice(eglDevice),
          mBlobCache(gl::kDefaultMaxProgramCacheMemoryBytes),
          mMemoryProgramCache(mBlobCache),
          mTerminatedByApi(false),
          mPendingInternalCleanup(false),
          mRefCount(0)
    {}
    ~ThreadSafeDisplay() override = default;

    void setLabel(EGLLabelKHR label) override;
    EGLLabelKHR getLabel() const override;

    // Returns whether the display is initialized and is not concurrently being terminated.  This
    // is what callers outside the display want: a display that is being terminated must already be
    // treated as no longer initialized.
    bool isInitializedAndNotTerminating() const;
    bool isDeviceLost() const;

    const DisplayExtensions &getExtensions() const { return mDisplayExtensions.get(); }
    const angle::FrontendFeatures &getFrontendFeatures() const { return mFrontendFeatures.get(); }
    const Caps &getCaps() const { return mCaps.get(); }

    const std::string &getExtensionString() const { return mDisplayExtensionString.get(); }
    const std::string &getVendorString() const { return mVendorString.get(); }
    const std::string &getVersionString() const { return mVersionString.get(); }
    const std::string &getClientAPIString() const { return mClientAPIString.get(); }
    const std::string &getRendererString() const { return mRendererString.get(); }

    Device *getDevice() const { return mDevice.get(); }

    size_t getFeatureCount() const { return mFeatures->size(); }
    const char *queryStringi(const EGLint name, const EGLint index) const;
    EGLAttrib queryAttrib(const EGLint attribute) const;

    std::vector<const Config *> getConfigs(const AttributeMap &attribs) const;
    std::vector<const Config *> chooseConfig(const AttributeMap &attribs) const;
    bool isValidConfig(const Config *config) const;

    EGLint programCacheGetAttrib(EGLenum attrib) const;
    Error programCacheQuery(EGLint index,
                            std::optional<angle::Span<uint8_t>> keyOut,
                            EGLint *keysize,
                            std::optional<angle::Span<uint8_t>> binaryOut,
                            EGLint *binarysize) const;
    Error programCachePopulate(angle::Span<const uint8_t> key, angle::Span<const uint8_t> binary);
    EGLint programCacheResize(EGLint limit, EGLenum mode);

    // Note that Display::getImplementation() hides this one and returns the rx::DisplayImpl
    // instead, so the impl that is retrieved depends on the static type of the display.
    rx::ThreadSafeDisplayImpl *getImplementation() const { return mThreadSafeImpl; }

    Error createSync(const gl::Context *currentContext,
                     EGLenum type,
                     const AttributeMap &attribs,
                     Sync **outSync);
    Sync *removeSync(egl::SyncID syncID);
    void releaseSync(Sync *sync);

    ScopedSyncRef getSync(egl::SyncID syncID) const;
    ScopedSyncMap getSyncsForCapture() const { return mSyncSet.getSyncsForCapture(); }
    bool isValidSync(SyncID sync) const;

    ScopedSurfaceRef getSurfaceRef(egl::SurfaceID surfaceID) const;
    ScopedSurfaceLockAndRef getSurface(egl::SurfaceID surfaceID) const;
    Error destroySurface(Surface *surface);

    // Returns the handle of the new image rather than the image itself, since another thread may
    // destroy the image as soon as it is added to the image map.
    Error createImage(const gl::Context *context,
                      EGLenum target,
                      EGLClientBuffer buffer,
                      const AttributeMap &attribs,
                      egl::ImageID *outImageID);
    Image *removeImage(egl::ImageID imageID);
    void releaseImage(Image *image) const;
    void releaseImageHandle(egl::ImageID imageID) const;

    ScopedImageRef getImageRef(egl::ImageID imageID) const;
    ScopedImageMap getImagesForCapture() const { return mState.imageMap.getImagesForCapture(); }

    // Once the new stream is in the stream set, another thread may destroy it, so callers must
    // only use |*outStream| as an opaque handle.
    Error createStream(const AttributeMap &attribs, Stream **outStream);
    Stream *removeStream(Stream *stream);
    void releaseStream(Stream *stream) const;
    ScopedStreamRef getStreamRef(Stream *stream) const;

    Error validateImageClientBuffer(const gl::Context *context,
                                    EGLenum target,
                                    EGLClientBuffer clientBuffer,
                                    const egl::AttributeMap &attribs) const;

    Error querySupportedCompressionRates(const Config *configuration,
                                         const AttributeMap &attributes,
                                         EGLint *rates,
                                         EGLint rate_size,
                                         EGLint *num_rates) const;

    bool supportsDmaBufFormat(EGLint format) const;
    Error queryDmaBufFormats(angle::Span<EGLint> formats, EGLint *num_formats) const;
    Error queryDmaBufModifiers(EGLint format,
                               EGLint max_modifiers,
                               EGLuint64KHR *modifiers,
                               EGLBoolean *external_only,
                               EGLint *num_modifiers) const;

    bool isValidContext(gl::ContextID contextID) const;

    // Looks up a context and references it, so that it stays alive, and in the context map, even
    // if another thread destroys it, while the returned ScopedContextRef does.  The EGL entry
    // points that take a context handle hold one until they return, and pass the context on
    // instead of its handle.  eglDestroyContext() hands its reference over to destroyContext().
    ScopedContextRef getContextRef(gl::ContextID contextID) const;
    std::vector<ScopedContextRef> getContextRefs() const;
    // Drops a reference to a context, see ~ScopedContextRef().  If it was the last one to a
    // destroyed context, this frees the context on the calling thread (see destroyContextImpl()).
    Error releaseContextRef(gl::Context *context);

    Error handleGPUSwitch();
    Error forceGPUSwitch(EGLint gpuIDHigh, EGLint gpuIDLow);
    Error waitUntilWorkScheduled();

    angle::ScratchBuffer requestScratchBuffer() { return mScratchBuffers.requestScratchBuffer(); }
    void returnScratchBuffer(angle::ScratchBuffer scratchBuffer)
    {
        mScratchBuffers.returnScratchBuffer(std::move(scratchBuffer));
    }

    angle::ScratchBuffer requestZeroFilledBuffer()
    {
        return mZeroFilledBuffers.requestScratchBuffer();
    }
    void returnZeroFilledBuffer(angle::ScratchBuffer zeroFilledBuffer)
    {
        mZeroFilledBuffers.returnScratchBuffer(std::move(zeroFilledBuffer));
    }

    // Locks the ContextMutexes of |previousContext| and |context|, and calls makeCurrentLocked().
    Error makeCurrent(Thread *thread,
                      gl::Context *previousContext,
                      Surface *drawSurface,
                      Surface *readSurface,
                      gl::Context *context);
    // The caller must lock the ContextMutexes of |previousContext| and |context| with a
    // ScopedContextMutexesLock, which keeps them alive if |previousContext| is freed.  It must also
    // hold a reference to |context|, see ScopedContextRef.
    Error makeCurrentLocked(Thread *thread,
                            gl::Context *previousContext,
                            Surface *drawSurface,
                            Surface *readSurface,
                            gl::Context *context);

    // After eglTerminate(), makeCurrent() schedules an internal cleanup of the display whenever the
    // current context changes.  The cleanup invalidates the contexts that are no longer current,
    // and terminates the display once none are left.  Entry points that lock the display run it
    // before unlocking it (see Display::onUnlockMutex()), and eglMakeCurrent() runs it in an
    // unlocked tail call.
    bool hasPendingInternalCleanup() const
    {
        return mPendingInternalCleanup.load(std::memory_order_acquire);
    }
    // Runs the internal cleanup if it is still pending.  This locks the display and waits until no
    // other thread references it, so the calling thread must not hold a reference to the display,
    // nor any of its surface or context locks.
    void runPendingInternalCleanup() const;

    Error destroySurfaceImpl(Surface *surface);

    // Frees a destroyed context, which ContextMap::releaseRef() removed from the context map.  The
    // caller must lock its ContextMutex, and keep the mutex alive.
    Error destroyContextImpl(gl::Context *context);

  protected:
    void addRef() const
    {
        // Calling addRef() a second time on a thread that already holds a display reference is
        // forbidden: if another thread enters terminate() in between, it will set kTerminatingBit
        // and block in waitUntilUnreferenced(1) waiting for this thread's first reference to be
        // released, while this second addRef() spins waiting for kTerminatingBit to clear,
        // resulting in a deadlock. Code that runs while the current thread already holds a
        // reference must rely on that reference instead.
        AssertCurrentThreadNotHoldingDisplayRefCount();

        // std::memory_order_relaxed might be sufficient here, but std::memory_order_acquire is used
        // for safety since there is no performance difference.
        uint32_t count = mRefCount.load(std::memory_order_acquire);
        for (;;)
        {
            while ((count & kTerminatingBit) != 0)
            {
                std::this_thread::yield();
                count = mRefCount.load(std::memory_order_acquire);
            }
            if (mRefCount.compare_exchange_weak(count, count + 1, std::memory_order_acquire,
                                                std::memory_order_acquire))
            {
                IncrementCurrentThreadDisplayRefCount();
                return;
            }
        }
    }
    void releaseRef() const
    {
        DecrementCurrentThreadDisplayRefCount();
        uint32_t prev = mRefCount.fetch_sub(1, std::memory_order_release);
        ASSERT((prev & kRefCountMask) > 0);
    }

    bool isTerminating() const;

    // Returns whether the display has been initialized, disregarding whether it is currently being
    // terminated.  This remains stable for as long as a display reference is held, since
    // terminate() only clears the bit after waitUntilUnreferenced().  Callers that must also
    // account for a concurrent terminate() want isInitializedAndNotTerminating() instead.
    bool isInitialized() const;
    // Both of these must be called with mDisplayMutex held.
    void setInitialized();
    void setUninitialized();

    Error restoreLostDevice() const;

    // The high bits of mRefCount hold flags; the remaining bits hold the reference count itself.
    // Keeping the initialized flag in the same word as the terminating flag lets
    // isInitializedAndNotTerminating() observe the two as a consistent pair with a single load.
    static constexpr uint32_t kTerminatingBit = 1u << 31;
    static constexpr uint32_t kInitializedBit = 1u << 30;
    static constexpr uint32_t kRefCountMask   = ~(kTerminatingBit | kInitializedBit);

    DisplayState mState;

    rx::ThreadSafeDisplayImpl *mThreadSafeImpl;

    DisplayInitOnly<DisplayExtensions> mDisplayExtensions;
    DisplayInitOnly<angle::FrontendFeatures> mFrontendFeatures;
    DisplayInitOnly<Caps> mCaps;

    DisplayInitOnly<ConfigSet> mConfigSet;

    DisplayInitOnly<std::string> mDisplayExtensionString;
    DisplayDynamicString mVendorString;
    DisplayInitOnly<std::string> mVersionString;
    DisplayInitOnly<std::string> mClientAPIString;
    DisplayInitOnly<std::string> mRendererString;

    DisplayInitOnly<Device *> mDevice;
    DisplayInitOnly<angle::FeatureList> mFeatures;

    SyncSet mSyncSet;
    StreamSet mStreamSet;

    ScratchBuffers mScratchBuffers;
    ScratchBuffers mZeroFilledBuffers;

    BlobCache mBlobCache;
    gl::MemoryProgramCache mMemoryProgramCache;

    std::atomic<bool> mTerminatedByApi;
    mutable std::atomic<bool> mPendingInternalCleanup;

    // Only these ScopedDisplay classes could directly access the RefCount.
    template <typename DisplayT>
    friend class ScopedDisplayLockAndRefT;
    template <typename DisplayT>
    friend class ScopedDisplayRefT;
    mutable std::atomic<uint32_t> mRefCount;
};

class Display final : public angle::ObserverInterface, public ThreadSafeDisplay
{
  public:
    ~Display() override;

    // Observer implementation.
    void onSubjectStateChange(angle::SubjectIndex index, angle::SubjectMessage message) override;

    Error initialize();

    enum class TerminateReason
    {
        Api,
        InternalCleanup,

        InvalidEnum,
        EnumCount = InvalidEnum,
    };
    Error terminate(Thread *thread, TerminateReason terminateReason);

    // Called on eglReleaseThread. Backends can tear down thread-specific backend state through
    // this function.
    Error releaseThread();

    static Display *GetDisplayFromDevice(Device *device, const AttributeMap &attribMap);
    static Display *GetDisplayFromNativeDisplay(EGLenum platform,
                                                EGLNativeDisplayType nativeDisplay,
                                                const AttributeMap &attribMap);
    static Display *GetExistingDisplayFromNativeDisplay(EGLNativeDisplayType nativeDisplay);

    using EglDisplaySet = angle::HashSet<Display *>;

    static const ClientExtensions &GetClientExtensions();
    static const std::string &GetClientExtensionString();

    // eglCreatePlatformWindowSurface and its EXT variant take the native window as a void * whose
    // interpretation is platform specific: the EGL/X11 platform extension specifies a pointer to
    // an X11 Window, while EGLNativeWindowType for X11 is the Window (XID) itself.  For the other
    // window systems the void * is already the EGLNativeWindowType value.
    // https://www.khronos.org/registry/EGL/extensions/KHR/EGL_KHR_platform_x11.txt
    EGLNativeWindowType getNativeWindowForCreatePlatformWindowSurface(
        const void *nativeWindow) const;

    Error createWindowSurface(const Config *configuration,
                              EGLNativeWindowType window,
                              const AttributeMap &attribs,
                              Surface **outSurface);
    Error createPbufferSurface(const Config *configuration,
                               const AttributeMap &attribs,
                               Surface **outSurface);
    Error createPbufferFromClientBuffer(const Config *configuration,
                                        EGLenum buftype,
                                        EGLClientBuffer clientBuffer,
                                        const AttributeMap &attribs,
                                        Surface **outSurface);
    Error createPixmapSurface(const Config *configuration,
                              NativePixmapType nativePixmap,
                              const AttributeMap &attribs,
                              Surface **outSurface);

    Error createContext(const Config *configuration,
                        gl::Context *shareContext,
                        const AttributeMap &attribs,
                        gl::Context **outContext);

    // Drops a reference to |context| that the caller hands over (see ScopedContextRef::release()).
    Error destroyContext(gl::Context *context);

    bool isValidNativeWindow(EGLNativeWindowType window) const;

    Error validateClientBuffer(const Config *configuration,
                               EGLenum buftype,
                               EGLClientBuffer clientBuffer,
                               const AttributeMap &attribs) const;
    Error validatePixmap(const Config *config,
                         EGLNativePixmapType pixmap,
                         const AttributeMap &attributes) const;

    static bool isValidDisplay(const Display *display);
    static bool isValidNativeDisplay(EGLNativeDisplayType display);
    static bool hasExistingWindowSurface(EGLNativeWindowType window);

    bool testDeviceLost();
    void notifyDeviceLost();

    void setBlobCacheFuncs(EGLSetBlobFuncANDROID set, EGLGetBlobFuncANDROID get);
    bool areBlobCacheFuncsSet() const { return mBlobCache.areBlobCacheFuncsSet(); }
    BlobCache &getBlobCache() { return mBlobCache; }

    static EGLClientBuffer GetNativeClientBuffer(const struct AHardwareBuffer *buffer);
    static Error CreateNativeClientBuffer(const egl::AttributeMap &attribMap,
                                          EGLClientBuffer *eglClientBuffer);

    Error waitClient(const gl::Context *context);
    Error waitNative(const gl::Context *context, EGLint engine);

    // Builds the renderer string used to snapshot eglQueryString(EGL_RENDERER_STRING_ANGLE) in
    // initialize() and to populate glGetString(GL_RENDERER).
    // Safe to call without mDisplayMutex when a context is current on the calling thread.
    std::string generateRendererString(bool includeFullVersion) const;

    std::string getBackendRendererDescription() const;
    std::string getBackendVendorString() const;
    std::string getBackendVersionString(bool includeFullVersion) const;

    const AttributeMap &getAttributeMap() const { return mAttributeMap; }
    EGLNativeDisplayType getNativeDisplayId() const { return mState.displayId; }

    rx::DisplayImpl *getImplementation() const { return mImplementation; }
    Surface *getWGLSurface() const;
    EGLenum getPlatform() const { return mPlatform; }

    gl::Version getMaxSupportedESVersion() const;

    const DisplayState &getState() const { return mState; }

    const angle::FeatureList &getFeatures() const { return mFeatures.get(); }

    // EGL_ANGLE_lose_device
    egl::Error loseDevice();

    void lockVulkanQueue();
    void unlockVulkanQueue();

    std::shared_ptr<angle::WorkerThreadPool> getSingleThreadPool() const
    {
        return mState.singleThreadPool;
    }
    std::shared_ptr<angle::WorkerThreadPool> getMultiThreadPool() const
    {
        return mState.multiThreadPool;
    }

    angle::ImageLoadContext getImageLoadContext() const;

    // Initialize thread-local variables used by the Display and its backing implementations.  This
    // includes:
    //
    // - The unlocked tail call to be run at the end of the entry point.
    // - Scratch space for an egl::Error used by the backends (this is not used by all backends, and
    //   access *must* be restricted to backends that use it).
    //
    static void InitTLS();
    static angle::UnlockedTailCall *GetCurrentThreadUnlockedTailCall();
    static Error *GetCurrentThreadErrorScratchSpace();

    void releaseDisplayShareGroupResources(const gl::Context &context);

  private:
    friend class ThreadSafeDisplay;

    Display(EGLenum platform, EGLNativeDisplayType displayId, Device *eglDevice);

    void setAttributes(const AttributeMap &attribMap) { mAttributeMap = attribMap; }
    void setupDisplayPlatform(rx::DisplayImpl *impl);

    DisplayExtensions generateDisplayExtensions() const;
    std::string generateVendorString() const;
    void initializeFrontendFeatures(angle::FrontendFeatures *frontendFeatures) const;

    Error destroyInvalidEglObjects();

    void initFromDevice(Device *device, const AttributeMap &attribMap);
    bool initFromNativeDisplay(const AttributeMap &attribMap, const EGLAttrib nativePlatformType);

    void waitUntilUnreferenced(uint32_t expectedCount);

    rx::DisplayImpl *mImplementation;
    angle::ObserverBinding mGPUSwitchedBinding;

    AttributeMap mAttributeMap;

    Surface *mSurface;
    EGLenum mPlatform;

    // mManagersMutex protects mTextureManager and mSemaphoreManager
    ContextMutex *mManagersMutex;
    gl::TextureManager *mTextureManager;
    gl::SemaphoreManager *mSemaphoreManager;

    gl::MemoryShaderCache mMemoryShaderCache;
    size_t mGlobalTextureShareGroupUsers;
    size_t mGlobalSemaphoreShareGroupUsers;

    void onUnlockMutex();

    // Only these ScopedDisplay classes could directly access the lock.
    friend class ScopedDisplayMutexLock;
    template <typename DisplayT>
    friend class ScopedDisplayLockAndRefT;
    mutable angle::SimpleMutex mDisplayMutex;
};

class DisplayInitKey final : angle::NonCopyable
{
  private:
    friend Display::~Display();
    friend Error Display::initialize();
    friend Error Display::terminate(Thread *thread, Display::TerminateReason terminateReason);
    DisplayInitKey() = default;
};

class DisplayDynamicStringKey final : angle::NonCopyable
{
  private:
    friend Error Display::initialize();
    friend void Display::onSubjectStateChange(angle::SubjectIndex index,
                                              angle::SubjectMessage message);
    DisplayDynamicStringKey() = default;
};

template <typename DisplayT>
class [[nodiscard]] ScopedDisplayRefT final
{
  public:
    ScopedDisplayRefT() : mDisplay(nullptr) {}
    explicit ScopedDisplayRefT(DisplayT &display) : mDisplay(&display) { mDisplay->addRef(); }
    ~ScopedDisplayRefT()
    {
        if (mDisplay != nullptr)
        {
            mDisplay->releaseRef();
        }
    }

    ScopedDisplayRefT(const ScopedDisplayRefT &)            = delete;
    ScopedDisplayRefT &operator=(const ScopedDisplayRefT &) = delete;
    ScopedDisplayRefT(ScopedDisplayRefT &&)                 = delete;
    ScopedDisplayRefT &operator=(ScopedDisplayRefT &&)      = delete;

    DisplayT *get() const { return mDisplay; }

  private:
    DisplayT *mDisplay;
};

class [[nodiscard]] ScopedDisplayMutexLock final
{
  public:
    ScopedDisplayMutexLock() = default;
    explicit ScopedDisplayMutexLock(const Display &display) : mLock(display.mDisplayMutex) {}

    ScopedDisplayMutexLock(const ScopedDisplayMutexLock &)            = delete;
    ScopedDisplayMutexLock &operator=(const ScopedDisplayMutexLock &) = delete;

    ScopedDisplayMutexLock(ScopedDisplayMutexLock &&)            = delete;
    ScopedDisplayMutexLock &operator=(ScopedDisplayMutexLock &&) = delete;

  private:
    std::unique_lock<angle::SimpleMutex> mLock;
};

// ScopedDisplayLockAndRefT locks mDisplayMutex before incrementing mRefCount on construction,
// and decrements mRefCount before unlocking mDisplayMutex on destruction (via C++ reverse member
// declaration destruction order).
// The lock must be taken before the reference count is increased to prevent deadlock with
// Display::waitUntilUnreferenced(), which holds mDisplayMutex while waiting for outstanding
// references from other threads to be released.
template <typename DisplayT>
class [[nodiscard]] ScopedDisplayLockAndRefT final
{
  public:
    ScopedDisplayLockAndRefT() = default;
    explicit ScopedDisplayLockAndRefT(DisplayT &display) : mLock(display), mDisplay(display) {}
    ~ScopedDisplayLockAndRefT()
    {
        if (mDisplay.get() != nullptr)
        {
            mDisplay.get()->onUnlockMutex();
        }
    }

    ScopedDisplayLockAndRefT(const ScopedDisplayLockAndRefT &)            = delete;
    ScopedDisplayLockAndRefT &operator=(const ScopedDisplayLockAndRefT &) = delete;

    ScopedDisplayLockAndRefT(ScopedDisplayLockAndRefT &&)            = delete;
    ScopedDisplayLockAndRefT &operator=(ScopedDisplayLockAndRefT &&) = delete;

    DisplayT *get() const { return mDisplay.get(); }

  private:
    // mLock must be declared before mDisplay to ensure mDisplayMutex is locked before mRefCount
    // is incremented on construction, and mRefCount is decremented before mDisplayMutex is
    // unlocked on destruction.
    ScopedDisplayMutexLock mLock;
    ScopedDisplayRefT<DisplayT> mDisplay;
};

}  // namespace egl

#endif  // LIBANGLE_DISPLAY_H_
