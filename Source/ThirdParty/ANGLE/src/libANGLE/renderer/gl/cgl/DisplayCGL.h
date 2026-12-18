//
// Copyright 2015 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

// DisplayCGL.h: CGL implementation of egl::Display

#ifndef LIBANGLE_RENDERER_GL_CGL_DISPLAYCGL_H_
#define LIBANGLE_RENDERER_GL_CGL_DISPLAYCGL_H_

#include <atomic>
#include <string>
#include <unordered_set>
#include <vector>

#include "common/SimpleMutex.h"
#include "libANGLE/renderer/gl/DisplayGL.h"

struct _CGLContextObject;
typedef _CGLContextObject *CGLContextObj;

struct _CGLPixelFormatObject;
typedef _CGLPixelFormatObject *CGLPixelFormatObj;

namespace rx
{

struct EnsureCGLContextIsCurrent : angle::NonCopyable
{
  public:
    EnsureCGLContextIsCurrent(CGLContextObj context);
    ~EnsureCGLContextIsCurrent();

  private:
    CGLContextObj mOldContext;
    bool mResetContext;
};

class DisplayCGL : public DisplayGL, public ThreadSafeDisplayGL
{
  public:
    DisplayCGL(const egl::DisplayState &state);
    ~DisplayCGL() override;

    egl::Error initialize(egl::Display *display) override;
    void terminate() override;
    egl::Error releaseThread() override;

    egl::Error makeCurrent(egl::Surface *drawSurface,
                           egl::Surface *readSurface,
                           gl::Context *context) override;

    SurfaceImpl *createWindowSurface(const egl::SurfaceState &state,
                                     EGLNativeWindowType window,
                                     const egl::AttributeMap &attribs) override;
    SurfaceImpl *createPbufferSurface(const egl::SurfaceState &state,
                                      const egl::AttributeMap &attribs) override;
    SurfaceImpl *createPbufferFromClientBuffer(const egl::SurfaceState &state,
                                               EGLenum buftype,
                                               EGLClientBuffer clientBuffer,
                                               const egl::AttributeMap &attribs) override;
    SurfaceImpl *createPixmapSurface(const egl::SurfaceState &state,
                                     NativePixmapType nativePixmap,
                                     const egl::AttributeMap &attribs) override;

    ContextImpl *createContext(const gl::State &state,
                               gl::ErrorSet *errorSet,
                               const egl::Config *configuration,
                               const gl::Context *shareContext,
                               const egl::AttributeMap &attribs) override;

    egl::ConfigSet generateConfigs() override;

    bool isValidNativeWindow(EGLNativeWindowType window) const override;
    egl::Error validateClientBuffer(const egl::Config *configuration,
                                    EGLenum buftype,
                                    EGLClientBuffer clientBuffer,
                                    const egl::AttributeMap &attribs) const override;

    DeviceImpl *createDevice() override;

    egl::Error waitClient(const gl::Context *context) override;
    egl::Error waitUntilWorkScheduled(egl::ThreadSafeDisplay *display) override;
    egl::Error waitNative(const gl::Context *context, EGLint engine) override;

    gl::Version getMaxSupportedESVersion() const override;

    CGLContextObj getCGLContext() const;
    CGLPixelFormatObj getCGLPixelFormat() const;

    void initializeFrontendFeatures(angle::FrontendFeatures *features) const override;

    void populateFeatureList(angle::FeatureList *features) override;

    RendererGL *getRenderer() const override;

    std::string getRendererDescription() override;
    std::string getVendorString() override;
    std::string getVersionString(bool includeFullVersion) override;

    // Support for dual-GPU MacBook Pros. Used only by ContextCGL. The use of
    // these entry points is gated by the presence of dual GPUs.
    egl::Error referenceDiscreteGPU();
    void unreferenceDiscreteGPU();
    egl::Error handleGPUSwitch(egl::ThreadSafeDisplay *display) override;
    egl::Error forceGPUSwitch(egl::ThreadSafeDisplay *display,
                              EGLint gpuIDHigh,
                              EGLint gpuIDLow) override;

    ThreadSafeDisplayImpl *getThreadSafeDisplayImpl() override { return this; }

  private:
    // Manages the refcounted discrete GPU pixel format used by EGL_ANGLE_power_preference on
    // dual-GPU Macs.  All methods lock mMutex since reference/unreference can run concurrently
    // from eglReleaseHighPowerGPUANGLE(), eglReacquireHighPowerGPUANGLE(), eglCreateContext(),
    // context destruction, and eglMakeCurrent() (checkStatus()).
    class DiscreteGPUManager final : angle::NonCopyable
    {
      public:
        DiscreteGPUManager()  = default;
        ~DiscreteGPUManager() = default;

        egl::Error reference();
        void unreference();
        void checkStatus();
        void terminate();

      private:
        angle::SimpleMutex mMutex;
        CGLPixelFormatObj mPixelFormat = nullptr;
        int mRefs                      = 0;
        // This comes from the ANGLE platform's DefaultMonotonicallyIncreasingTime. If the discrete
        // GPU is unref'd for the last time, this is set to the time of that last unref. If it
        // isn't activated again in 10 seconds, the discrete GPU pixel format is deleted.
        double mLastUnrefTime = 0.0;
    };

    // Caches the active GPU's GL vendor/renderer/version strings (updated at initialize() and on
    // GPU switch while mContextFlushMutex is held and mContext is current) so
    // getVendorString(), getRendererDescription(), and getVersionString() can be called safely
    // from any thread (including Context::makeCurrent() and Display's GPU-switch observer) without
    // concurrent CGL/GL calls or re-entering mContextFlushMutex.
    class CachedStrings final : angle::NonCopyable
    {
      public:
        CachedStrings()  = default;
        ~CachedStrings() = default;

        void update(std::string vendor,
                    std::string rendererDescription,
                    std::string fullVersion,
                    std::string shortVersion);
        void clear();

        std::string getVendor() const;
        std::string getRendererDescription() const;
        std::string getVersion(bool includeFullVersion) const;

      private:
        mutable angle::SimpleMutex mMutex;
        std::string mVendor;
        std::string mRendererDescription;
        std::string mFullVersion;
        std::string mShortVersion;
    };

    egl::Error makeCurrentSurfaceless(gl::Context *context) override;

    void generateExtensions(egl::DisplayExtensions *outExtensions) const override;
    void generateCaps(egl::Caps *outCaps) const override;

    void updateCachedStringsLocked();
    void setContextToGPU(egl::ThreadSafeDisplay *display, uint64_t gpuID, GLint virtualScreen);

    std::shared_ptr<RendererGL> mRenderer;

    egl::Display *mEGLDisplay;
    CGLContextObj mContext;

    angle::SimpleMutex mContextFlushMutex;
    std::unordered_set<uint64_t> mThreadsWithCurrentContext;

    CGLPixelFormatObj mPixelFormat;
    bool mSupportsGPUSwitching;
    std::atomic<uint64_t> mCurrentGPUID;
    DiscreteGPUManager mDiscreteGPUManager;
    CachedStrings mCachedStrings;

    // Init-time snapshot of mRenderer's features so Display::mFeatures does not alias
    // mRenderer->mFeatures across GPU switches.
    std::vector<angle::FeatureInfo> mFeatureSnapshot;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_GL_CGL_DISPLAYCGL_H_
