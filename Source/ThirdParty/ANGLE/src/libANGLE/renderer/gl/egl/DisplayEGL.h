//
// Copyright 2016 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

// DisplayEGL.h: Common across EGL parts of platform specific egl::Display implementations

#ifndef LIBANGLE_RENDERER_GL_EGL_DISPLAYEGL_H_
#define LIBANGLE_RENDERER_GL_EGL_DISPLAYEGL_H_

#include <map>
#include <string>
#include <vector>

#include "common/SimpleMutex.h"
#include "libANGLE/renderer/gl/DisplayGL.h"
#include "libANGLE/renderer/gl/egl/egl_utils.h"

namespace rx
{

class FunctionsEGL;
class FunctionsEGLDL;
class RendererEGL;

// DRM formats supported by the native display, lazily queried on first use.  ThreadSafeDisplayEGL
// reaches this from eglQueryDmaBufFormatsEXT() and eglQueryDmaBufModifiersEXT() on any thread
// without the display lock, so the formats are only accessible through these methods, which lock
// mMutex.
class DrmFormatCache final : angle::NonCopyable
{
  public:
    DrmFormatCache()  = default;
    ~DrmFormatCache() = default;

    // Returns whether |format| is one of the formats.
    bool contains(const FunctionsEGL *egl, EGLint format);
    // Returns the number of formats in |numFormats|, and copies as many of them as fit to
    // |formats|.
    void query(const FunctionsEGL *egl, angle::Span<EGLint> formats, EGLint *numFormats);
    // Drops the formats, so that they are queried again on next use.
    void reset();

  private:
    // Queries the formats from |egl|, unless they are already cached.  mMutex must be held.
    void ensureInitialized(const FunctionsEGL *egl);

    angle::SimpleMutex mMutex;
    std::vector<EGLint> mFormats;
    bool mInitialized = false;
};

// The native EGL function table is loaded during DisplayEGL::initialize() and is immutable
// afterwards, so creating sync objects out of it does not require the display lock.
class ThreadSafeDisplayEGL : public ThreadSafeDisplayGL
{
  public:
    ThreadSafeDisplayEGL()           = default;
    ~ThreadSafeDisplayEGL() override = default;

    egl::Error makeCurrent(egl::Surface *drawSurface,
                           egl::Surface *readSurface,
                           gl::Context *context) override;
    egl::Error beforeDestroyContext(const gl::Context *context) override;
    egl::Error afterDestroyContext() override;

    EGLSyncImpl *createSync() override;

    egl::Error validateImageClientBuffer(const gl::Context *context,
                                         EGLenum target,
                                         EGLClientBuffer clientBuffer,
                                         const egl::AttributeMap &attribs) const override;

    bool supportsDmaBufFormat(EGLint format) override;
    egl::Error queryDmaBufFormats(angle::Span<EGLint> formats, EGLint *numFormats) override;
    egl::Error queryDmaBufModifiers(EGLint format,
                                    EGLint maxModifiers,
                                    EGLuint64KHR *modifiers,
                                    EGLBoolean *externalOnly,
                                    EGLint *numModifiers) override;

  protected:
    struct CurrentNativeContext
    {
        EGLSurface surface = EGL_NO_SURFACE;
        EGLContext context = EGL_NO_CONTEXT;
        // True if the current context is an external context.  In that case, |context| is the
        // application's native context, which ANGLE never makes current itself, and |surface| is
        // unset, since ANGLE does not know the application's native surfaces.
        bool isExternalContext = false;
        bool needsRestore      = false;
    };
    angle::SimpleMutex mCurrentNativeContextsMutex;
    angle::HashMap<uint64_t, CurrentNativeContext> mCurrentNativeContexts;

    FunctionsEGLDL *mEGL    = nullptr;
    EGLSurface mMockPbuffer = EGL_NO_SURFACE;

    // Only written in DisplayEGL::initialize(), so it can be read without a lock.  If true, DMA-buf
    // formats and modifiers are not queried from the native display.
    bool mNoOpDmaBufImportModifiers = false;
    DrmFormatCache mDrmFormats;

  private:
    egl::Error makeCurrentSurfaceless(gl::Context *context) override;
};

class DisplayEGL : public DisplayGL, public ThreadSafeDisplayEGL
{
  public:
    DisplayEGL(const egl::DisplayState &state);
    ~DisplayEGL() override;

    ImageImpl *createImage(const egl::ImageState &state,
                           const gl::Context *context,
                           EGLenum target,
                           const egl::AttributeMap &attribs) override;

    void setBlobCacheFuncs(EGLSetBlobFuncANDROID set, EGLGetBlobFuncANDROID get) override;

    virtual void destroyNativeContext(EGLContext context);

    egl::Error initialize(egl::Display *display) override;
    void terminate() override;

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

    egl::Error waitClient(const gl::Context *context) override;
    egl::Error waitNative(const gl::Context *context, EGLint engine) override;

    gl::Version getMaxSupportedESVersion() const override;

    void initializeFrontendFeatures(angle::FrontendFeatures *features) const override;

    void populateFeatureList(angle::FeatureList *features) override;

    RendererGL *getRenderer() const override;

    ExternalImageSiblingImpl *createExternalImageSibling(const gl::Context *context,
                                                         EGLenum target,
                                                         EGLClientBuffer buffer,
                                                         const egl::AttributeMap &attribs) override;

    const FunctionsEGL *getFunctionsEGL() const;

    DeviceImpl *createDevice() override;

    ThreadSafeDisplayImpl *getThreadSafeDisplayImpl() override { return this; }

  protected:
    virtual EGLint fixSurfaceType(EGLint surfaceType) const;

  private:
    const char *getEGLPath() const;

    egl::Error initializeContext(EGLContext shareContext,
                                 const egl::AttributeMap &eglAttributes,
                                 EGLContext *outContext) const;

    void generateExtensions(egl::DisplayExtensions *outExtensions) const override;

    egl::Error createRenderer(EGLContext shareContext,
                              bool makeNewContextCurrent,
                              bool isExternalContext,
                              std::shared_ptr<RendererEGL> *outRenderer);

    template <typename T>
    void getConfigAttrib(EGLConfig config, EGLint attribute, T *value) const;

    template <typename T, typename U>
    void getConfigAttribIfExtension(EGLConfig config,
                                    EGLint attribute,
                                    T *value,
                                    const char *extension,
                                    const U &defaultValue) const;

    egl::Error findConfig(egl::Display *display,
                          bool forMockPbuffer,
                          EGLConfig *outConfig,
                          std::vector<EGLint> *outConfigAttribs);

    std::shared_ptr<RendererEGL> mRenderer;
    std::map<EGLAttrib, std::weak_ptr<RendererEGL>> mVirtualizationGroups;

    EGLConfig mConfig = EGL_NO_CONFIG_KHR;
    egl::AttributeMap mDisplayAttributes;
    std::vector<EGLint> mConfigAttribList;

    void generateCaps(egl::Caps *outCaps) const override;

    std::map<EGLint, EGLint> mConfigIds;

    bool mHasEXTCreateContextRobustness   = false;
    bool mHasNVRobustnessVideoMemoryPurge = false;

    bool mSupportsSurfaceless      = false;
    bool mSupportsNoConfigContexts = false;

    bool mSupportsDmaBufImportModifiers = false;
};

}  // namespace rx

#endif  // LIBANGLE_RENDERER_GL_EGL_DISPLAYEGL_H_
