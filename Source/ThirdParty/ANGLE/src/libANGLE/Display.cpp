//
// Copyright 2002 The ANGLE Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.
//

// Display.cpp: Implements the egl::Display class, representing the abstract
// display on which graphics are drawn. Implements EGLDisplay.
// [EGL 1.4] section 2.1.2 page 3.

#include "libANGLE/Display.h"
#include "common/unsafe_buffers.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <sstream>
#include <thread>
#include <vector>

#include <EGL/eglext.h>
#include <platform/PlatformMethods.h>

#include "anglebase/no_destructor.h"
#include "common/android_util.h"
#include "common/debug.h"
#include "common/mathutil.h"
#include "common/platform_helpers.h"
#include "common/string_utils.h"
#include "common/system_utils.h"
#include "common/tls.h"
#include "common/utilities.h"
#include "gpu_info_util/SystemInfo.h"
#include "image_util/loadimage.h"
#include "libANGLE/Constants.h"
#include "libANGLE/Context.h"
#include "libANGLE/Device.h"
#include "libANGLE/EGLSync.h"
#include "libANGLE/ErrorStrings.h"
#include "libANGLE/Image.h"
#include "libANGLE/LoggingAnnotator.h"
#include "libANGLE/ResourceManager.h"
#include "libANGLE/Stream.h"
#include "libANGLE/Surface.h"
#include "libANGLE/Thread.h"
#include "libANGLE/capture/FrameCapture.h"
#include "libANGLE/histogram_macros.h"
#include "libANGLE/renderer/DeviceImpl.h"
#include "libANGLE/renderer/DisplayImpl.h"
#include "libANGLE/renderer/EGLReusableSync.h"
#include "libANGLE/renderer/ImageImpl.h"
#include "libANGLE/trace.h"

#if defined(ANGLE_USE_PERFETTO)
#    include <perfetto/tracing/tracing.h>
#endif

#if defined(ANGLE_USE_X11) || defined(ANGLE_USE_WAYLAND)
#    include "common/linux/window_system.h"
#endif

#if defined(ANGLE_PLATFORM_APPLE)
#    include <dispatch/dispatch.h>
#    include "common/tls.h"
#endif

#if defined(ANGLE_ENABLE_D3D11)
#    include "libANGLE/renderer/d3d/DisplayD3D.h"
#endif

#if defined(ANGLE_ENABLE_OPENGL)
#    if defined(ANGLE_PLATFORM_WINDOWS)
#        include "libANGLE/renderer/gl/wgl/DisplayWGL.h"
#    elif ANGLE_ENABLE_CGL
#        include "libANGLE/renderer/gl/cgl/DisplayCGL.h"
#    elif defined(ANGLE_PLATFORM_LINUX)
#        include "libANGLE/renderer/gl/egl/DisplayEGL.h"
#        if defined(ANGLE_USE_X11)
#            include "libANGLE/renderer/gl/glx/DisplayGLX_api.h"
#        endif
#    elif defined(ANGLE_PLATFORM_ANDROID)
#        include "libANGLE/renderer/gl/egl/android/DisplayAndroid.h"
#    else
#        error Unsupported OpenGL platform.
#    endif
#endif

#if defined(ANGLE_ENABLE_NULL)
#    include "libANGLE/renderer/null/DisplayNULL.h"
#endif  // defined(ANGLE_ENABLE_NULL)

#if defined(ANGLE_ENABLE_WGPU)
#    include "libANGLE/renderer/wgpu/DisplayWgpu_api.h"
#endif

#if defined(ANGLE_ENABLE_VULKAN)
#    include "libANGLE/renderer/vulkan/DisplayVk_api.h"
#endif  // defined(ANGLE_ENABLE_VULKAN)

#if defined(ANGLE_ENABLE_METAL)
#    include "libANGLE/renderer/metal/DisplayMtl_api.h"
#endif  // defined(ANGLE_ENABLE_METAL)

namespace egl
{

namespace
{
#if defined(ANGLE_USE_PERFETTO)
#    if defined(ANGLE_PLATFORM_ANDROID) && PERFETTO_BUILDFLAG(PERFETTO_IPC)
bool isPerfettoTraceEnabledOnAndroid()
{
    std::string debugAngleEnablePerfetto;
    return angle::android::GetSystemProperty("debug.angle.perfetto_trace.enabled",
                                             &debugAngleEnablePerfetto) &&
           debugAngleEnablePerfetto == "1";
}
#    endif  // defined(ANGLE_PLATFORM_ANDROID) && PERFETTO_BUILDFLAG(PERFETTO_IPC)

void MaybeInitializePerfetto()
{
    // TrackEvent::Register() can only be done after Perfetto itself has been
    // initialized (typically by the embedder).
    // Android process doesn't initialize Perfetto by default, so we will
    // initialize it with perfetto::kSystemBackend when:
    // 1) debug.angle.perfetto_trace.enabled is set to 1.
    // 2) PERFETTO_IPC is defined.
    static std::once_flag sInitOnce;
    std::call_once(sInitOnce, []() {
#    if defined(ANGLE_PLATFORM_ANDROID) && PERFETTO_BUILDFLAG(PERFETTO_IPC)
        if (!perfetto::Tracing::IsInitialized() && isPerfettoTraceEnabledOnAndroid())
        {
            perfetto::TracingInitArgs args;
            args.backends = perfetto::kSystemBackend;
            perfetto::Tracing::Initialize(args);
        }
#    endif  // defined(ANGLE_PLATFORM_ANDROID) && PERFETTO_BUILDFLAG(PERFETTO_IPC)
        // If Perfetto is already initialized, register ANGLE's categories now.
        if (perfetto::Tracing::IsInitialized())
        {
            angle_tracing::TrackEvent::Register();
        }
    });
}
#endif  // defined(ANGLE_USE_PERFETTO)

struct TLSData
{
    angle::UnlockedTailCall unlockedTailCall;
    Error errorScratchSpace;
#if defined(ANGLE_ENABLE_ASSERTS)
    uint32_t displayRefCount = 0;
#endif

    TLSData();
};

TLSData::TLSData() : errorScratchSpace(0) {}

#if defined(ANGLE_PLATFORM_APPLE)
// TODO(http://anglebug.com/42264979): Due to a bug in Apple's dyld loader, `thread_local` will
// cause excessive memory use. Temporarily avoid it by using pthread's thread local storage instead.
static angle::TLSIndex GetDisplayTLSIndex()
{
    static angle::TLSIndex DisplayIndex = TLS_INVALID_INDEX;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      ASSERT(DisplayIndex == TLS_INVALID_INDEX);
      DisplayIndex = angle::CreateTLSIndex(nullptr);
    });
    return DisplayIndex;
}
TLSData *GetDisplayTLS()
{
    angle::TLSIndex DisplayIndex = GetDisplayTLSIndex();
    ASSERT(DisplayIndex != TLS_INVALID_INDEX);
    return static_cast<TLSData *>(angle::GetTLSValue(DisplayIndex));
}
void SetDisplayTLS(TLSData *tlsData)
{
    angle::TLSIndex DisplayIndex = GetDisplayTLSIndex();
    ASSERT(DisplayIndex != TLS_INVALID_INDEX);
    angle::SetTLSValue(DisplayIndex, tlsData);
}
#else
// Tail calls generated during execution of the entry point, to be run at the end of the entry
// point.  gTLSData->unlockedTailCall.run() is called at the end of any EGL entry point that is
// expected to generate such calls.  At the end of every other call, it is asserted that this is
// empty.
thread_local TLSData *gDisplayTLS = nullptr;

TLSData *GetDisplayTLS()
{
    return gDisplayTLS;
}
#endif

constexpr angle::SubjectIndex kGPUSwitchedSubjectIndex = 0;

static constexpr size_t kWindowSurfaceMapSize = 32;
typedef angle::FlatUnorderedMap<EGLNativeWindowType, Surface *, kWindowSurfaceMapSize>
    WindowSurfaceMap;
// Get a map of all EGL window surfaces to validate that no window has more than one EGL surface
// associated with it.
static WindowSurfaceMap *GetWindowSurfaces()
{
    static angle::base::NoDestructor<WindowSurfaceMap> windowSurfaces;
    return windowSurfaces.get();
}

size_t EGLStringArrayHash(const char **ary)
{
    size_t hash = 0;
    if (ary != nullptr)
    {
        for (; *ary != nullptr; ANGLE_UNSAFE_TODO(ary++))
        {
            hash ^= std::hash<std::string>{}(std::string(*ary));
        }
    }
    return hash;
}

// EGL_PLATFORM_ANGLE_VULKAN_DEVICE_UUID_ANGLE and
// EGL_PLATFORM_ANGLE_VULKAN_DRIVER_UUID_ANGLE are pointers to kVulkanUUIDSize
// bytes rather than values, so everything that outlives eglGetPlatformDisplay
// holds a copy of the pointed-to bytes.  Keying the display map on the pointer
// itself would both separate displays that requested the same device through
// different buffers and alias displays whose buffers happened to be reused at
// the same address.
//
// An absent attribute yields an all-zero UUID, matching the convention used for
// the other attributes in the key.
VulkanUUID EGLAttribToVulkanUUID(EGLAttrib attrib)
{
    VulkanUUID uuid = {};
    if (attrib != 0)
    {
        // SAFETY: the extension requires the attribute to point to
        // kVulkanUUIDSize bytes, which is exactly the size of `uuid`.
        ANGLE_UNSAFE_BUFFERS(
            memcpy(uuid.data(), reinterpret_cast<const uint8_t *>(attrib), kVulkanUUIDSize));
    }
    return uuid;
}

// DisplayState keeps an absent attribute distinct from a UUID value, because
// the Vulkan backend matches a physical device by UUID only when one was
// actually requested.
std::optional<VulkanUUID> EGLAttribToOptionalVulkanUUID(EGLAttrib attrib)
{
    if (attrib == 0)
    {
        return std::nullopt;
    }
    return EGLAttribToVulkanUUID(attrib);
}

struct ANGLEPlatformDisplay
{
    ANGLEPlatformDisplay() = default;

    ANGLEPlatformDisplay(EGLNativeDisplayType nativeDisplayType)
        : nativeDisplayType(nativeDisplayType)
    {}

    ANGLEPlatformDisplay(EGLNativeDisplayType nativeDisplayType,
                         EGLAttrib powerPreference,
                         EGLAttrib platformANGLEType,
                         EGLAttrib deviceIdHigh,
                         EGLAttrib deviceIdLow,
                         EGLAttrib displayKey,
                         EGLAttrib nativePlatformType,
                         EGLAttrib x11VisualID,
                         EGLAttrib vulkanDeviceUUID,
                         EGLAttrib vulkanDriverUUID,
                         EGLAttrib vulkanDriverID,
                         EGLAttrib enabledFeatureOverrides,
                         EGLAttrib disabledFeatureOverrides,
                         EGLAttrib disableAllNonOverriddenFeatures)
        : nativeDisplayType(nativeDisplayType),
          powerPreference(powerPreference),
          platformANGLEType(platformANGLEType),
          deviceIdHigh(deviceIdHigh),
          deviceIdLow(deviceIdLow),
          displayKey(displayKey),
          nativePlatformType(nativePlatformType),
          x11VisualID(x11VisualID),
          vulkanDeviceUUID(EGLAttribToVulkanUUID(vulkanDeviceUUID)),
          vulkanDriverUUID(EGLAttribToVulkanUUID(vulkanDriverUUID)),
          vulkanDriverID(vulkanDriverID),
          disableAllNonOverriddenFeatures(static_cast<bool>(disableAllNonOverriddenFeatures))
    {
        enabledFeatureOverridesHash =
            EGLStringArrayHash(reinterpret_cast<const char **>(enabledFeatureOverrides));
        disabledFeatureOverridesHash =
            EGLStringArrayHash(reinterpret_cast<const char **>(disabledFeatureOverrides));
    }

    auto tie() const
    {
        return std::tie(nativeDisplayType, powerPreference, platformANGLEType, deviceIdHigh,
                        deviceIdLow, displayKey, nativePlatformType, x11VisualID, vulkanDeviceUUID,
                        vulkanDriverUUID, vulkanDriverID, enabledFeatureOverridesHash,
                        disabledFeatureOverridesHash, disableAllNonOverriddenFeatures);
    }

    EGLNativeDisplayType nativeDisplayType{EGL_DEFAULT_DISPLAY};
    EGLAttrib powerPreference{EGL_LOW_POWER_ANGLE};
    EGLAttrib platformANGLEType{EGL_PLATFORM_ANGLE_TYPE_DEFAULT_ANGLE};
    EGLAttrib deviceIdHigh{0};
    EGLAttrib deviceIdLow{0};
    EGLAttrib displayKey{0};
    EGLAttrib nativePlatformType{0};
    EGLAttrib x11VisualID{0};
    VulkanUUID vulkanDeviceUUID{};
    VulkanUUID vulkanDriverUUID{};
    EGLAttrib vulkanDriverID{0};
    size_t enabledFeatureOverridesHash;
    size_t disabledFeatureOverridesHash;
    bool disableAllNonOverriddenFeatures;
};

inline bool operator==(const ANGLEPlatformDisplay &a, const ANGLEPlatformDisplay &b)
{
    return a.tie() == b.tie();
}

template <typename Key, size_t N>
class PlatformDisplayMap : angle::NonCopyable
{
  public:
    PlatformDisplayMap() = default;

    Display *get(const Key &key)
    {
        std::lock_guard<angle::SimpleMutex> lock(mMutex);
        auto iter = mDisplays.find(key);
        return (iter != mDisplays.end()) ? iter->second : nullptr;
    }

    template <typename CreateDisplayFunc>
    Display *getOrInsert(const Key &key, CreateDisplayFunc createDisplayFunc)
    {
        std::lock_guard<angle::SimpleMutex> lock(mMutex);
        auto iter = mDisplays.find(key);
        if (iter != mDisplays.end())
        {
            return iter->second;
        }

        Display *display = createDisplayFunc();
        if (display != nullptr)
        {
            mDisplays.insert(std::make_pair(key, display));
        }
        return display;
    }

    Display *getDisplayFromDevice(Device *device)
    {
        // A display created through the ANGLE platform only ever uses the Device that it created
        // itself, so the owner of the Device identifies the display.  This avoids reading the
        // mDevice of the displays in the map, which other threads may concurrently modify in
        // Display::initialize() and Display::terminate().  Devices created with
        // eglCreateDeviceANGLE() have no owning display.
        Display *owningDisplay = device->getOwningDisplay();
        return owningDisplay != nullptr && contains(owningDisplay) ? owningDisplay : nullptr;
    }

    // Erasing by identity spares the caller of getOrInsert() from having to
    // reproduce the key later.  Some of the attributes a key is built from are
    // pointers into memory the application owns, which it is free to release
    // once eglGetPlatformDisplay has returned.
    void eraseDisplay(const Display *display)
    {
        std::lock_guard<angle::SimpleMutex> lock(mMutex);
        for (auto iter = mDisplays.begin(); iter != mDisplays.end(); ++iter)
        {
            if (iter->second == display)
            {
                mDisplays.erase(iter);
                return;
            }
        }
    }

    void erase(const Key &key)
    {
        std::lock_guard<angle::SimpleMutex> lock(mMutex);
        auto iter = mDisplays.find(key);
        if (iter != mDisplays.end())
        {
            mDisplays.erase(iter);
        }
    }

    bool contains(const egl::Display *display) const
    {
        std::lock_guard<angle::SimpleMutex> lock(mMutex);
        for (const auto &displayPair : mDisplays)
        {
            if (displayPair.second == display)
            {
                return true;
            }
        }
        return false;
    }

  private:
    angle::FlatUnorderedMap<Key, Display *, N> mDisplays;
    mutable angle::SimpleMutex mMutex;
};

static constexpr size_t kANGLEPlatformDisplayMapSize = 9;
using ANGLEPlatformDisplayMap =
    PlatformDisplayMap<ANGLEPlatformDisplay, kANGLEPlatformDisplayMapSize>;

static ANGLEPlatformDisplayMap *GetANGLEPlatformDisplayMap()
{
    static angle::base::NoDestructor<ANGLEPlatformDisplayMap> displays;
    return displays.get();
}

static constexpr size_t kDevicePlatformDisplayMapSize = 8;
using DevicePlatformDisplayMap = PlatformDisplayMap<Device *, kDevicePlatformDisplayMapSize>;

static DevicePlatformDisplayMap *GetDevicePlatformDisplayMap()
{
    static angle::base::NoDestructor<DevicePlatformDisplayMap> displays;
    return displays.get();
}

rx::DisplayImpl *CreateDisplayFromDevice(Device *eglDevice, const DisplayState &state)
{
    rx::DisplayImpl *impl = nullptr;

#if defined(ANGLE_ENABLE_D3D11)
    if (eglDevice->getExtensions().deviceD3D11)
    {
        impl = new rx::DisplayD3D(state);
    }
#endif

    ASSERT(impl != nullptr);
    return impl;
}

// On platforms with support for multiple back-ends, allow an environment variable to control
// the default.  This is useful to run angle with benchmarks without having to modify the
// benchmark source.  Possible values for this environment variable (ANGLE_DEFAULT_PLATFORM)
// are: vulkan, gl, d3d11, null.
EGLAttrib GetDisplayTypeFromEnvironment()
{
    std::string angleDefaultEnv = angle::GetEnvironmentVar("ANGLE_DEFAULT_PLATFORM");
    angle::ToLower(&angleDefaultEnv);

#if defined(ANGLE_ENABLE_VULKAN)
    if ((angleDefaultEnv == "vulkan") || (angleDefaultEnv == "vulkan-null") ||
        (angleDefaultEnv == "swiftshader"))
    {
        return EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE;
    }
#endif

#if defined(ANGLE_ENABLE_WGPU)
    if (angleDefaultEnv == "webgpu")
    {
        return EGL_PLATFORM_ANGLE_TYPE_WEBGPU_ANGLE;
    }
#endif

#if defined(ANGLE_ENABLE_OPENGL)
    if (angleDefaultEnv == "gl")
    {
        return EGL_PLATFORM_ANGLE_TYPE_OPENGLES_ANGLE;
    }
#endif

#if defined(ANGLE_ENABLE_D3D11)
    if (angleDefaultEnv == "d3d11")
    {
        return EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE;
    }
#endif

#if defined(ANGLE_ENABLE_METAL)
    if (angleDefaultEnv == "metal")
    {
        return EGL_PLATFORM_ANGLE_TYPE_METAL_ANGLE;
    }
#endif

#if defined(ANGLE_ENABLE_NULL)
    if (angleDefaultEnv == "null")
    {
        return EGL_PLATFORM_ANGLE_TYPE_NULL_ANGLE;
    }
#endif
#if defined(ANGLE_ENABLE_D3D11)
    return EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE;
#elif defined(ANGLE_ENABLE_VULKAN) && defined(ANGLE_PLATFORM_ANDROID)
    return EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE;
#elif defined(ANGLE_ENABLE_OPENGL)
#    if defined(ANGLE_PLATFORM_ANDROID) || defined(ANGLE_USE_GBM)
    return EGL_PLATFORM_ANGLE_TYPE_OPENGLES_ANGLE;
#    else
    return EGL_PLATFORM_ANGLE_TYPE_OPENGL_ANGLE;
#    endif
#elif defined(ANGLE_ENABLE_METAL)
    return EGL_PLATFORM_ANGLE_TYPE_METAL_ANGLE;
#elif defined(ANGLE_ENABLE_VULKAN)
    return EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE;
#elif defined(ANGLE_ENABLE_NULL)
    return EGL_PLATFORM_ANGLE_TYPE_NULL_ANGLE;
#else
#    error No default ANGLE platform type
#endif
}

EGLAttrib GetDeviceTypeFromEnvironment()
{
    std::string angleDefaultEnv = angle::GetEnvironmentVar("ANGLE_DEFAULT_PLATFORM");
    angle::ToLower(&angleDefaultEnv);

#if defined(ANGLE_ENABLE_VULKAN)
    if (angleDefaultEnv == "vulkan-null")
    {
        return EGL_PLATFORM_ANGLE_DEVICE_TYPE_NULL_ANGLE;
    }
    else if (angleDefaultEnv == "swiftshader")
    {
        return EGL_PLATFORM_ANGLE_DEVICE_TYPE_SWIFTSHADER_ANGLE;
    }
#endif
    return EGL_PLATFORM_ANGLE_DEVICE_TYPE_HARDWARE_ANGLE;
}

EGLAttrib GetPlatformTypeFromEnvironment()
{
#if defined(ANGLE_USE_X11) || defined(ANGLE_USE_WAYLAND)
    // Reached when the caller supplied no native platform type, as EGL 1.4
    // eglGetDisplay() cannot. Delegate to the shared policy so this implicit
    // choice agrees with the util window layer (common/linux/window_system.h).
#    if defined(ANGLE_USE_X11)
    constexpr bool kX11Compiled = true;
#    else
    constexpr bool kX11Compiled = false;
#    endif
#    if defined(ANGLE_USE_WAYLAND)
    constexpr bool kWaylandCompiled = true;
#    else
    constexpr bool kWaylandCompiled = false;
#    endif
    switch (angle::ChoosePreferredWindowSystem(kX11Compiled, kWaylandCompiled,
                                               angle::GetWindowSystemFromEnvironment()))
    {
        case angle::WindowSystem::X11:
            return EGL_PLATFORM_X11_EXT;
        case angle::WindowSystem::Wayland:
            return EGL_PLATFORM_WAYLAND_EXT;
        case angle::WindowSystem::Unspecified:
            break;
    }
    return 0;
#elif defined(ANGLE_USE_VULKAN_DISPLAY) && defined(ANGLE_VULKAN_DISPLAY_MODE_SIMPLE)
    return EGL_PLATFORM_VULKAN_DISPLAY_MODE_SIMPLE_ANGLE;
#elif defined(ANGLE_USE_VULKAN_DISPLAY) && defined(ANGLE_VULKAN_DISPLAY_MODE_HEADLESS)
    return EGL_PLATFORM_VULKAN_DISPLAY_MODE_HEADLESS_ANGLE;
#else
    return 0;
#endif
}

EGLAttrib GetPlatformTypeFromAttribs(EGLenum platform, const AttributeMap &attribMap)
{
    if (platform == EGL_PLATFORM_ANGLE_ANGLE)
    {
        return attribMap.get(EGL_PLATFORM_ANGLE_NATIVE_PLATFORM_TYPE_ANGLE, 0);
    }
    return platform;
}

rx::DisplayImpl *CreateDisplayFromAttribs(EGLAttrib displayType,
                                          EGLAttrib deviceType,
                                          EGLAttrib platformType,
                                          const DisplayState &state)
{
    ASSERT(displayType != EGL_PLATFORM_ANGLE_TYPE_DEFAULT_ANGLE);
    rx::DisplayImpl *impl = nullptr;

    switch (displayType)
    {
        case EGL_PLATFORM_ANGLE_TYPE_DEFAULT_ANGLE:
            UNREACHABLE();
            break;

        case EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE:
#if defined(ANGLE_ENABLE_D3D11)
            impl = new rx::DisplayD3D(state);
            break;
#else
            // A D3D display was requested on a platform that doesn't support it
            UNREACHABLE();
            break;
#endif

        case EGL_PLATFORM_ANGLE_TYPE_OPENGL_ANGLE:
#if defined(ANGLE_ENABLE_OPENGL)
#    if defined(ANGLE_PLATFORM_WINDOWS)
            impl = new rx::DisplayWGL(state);
            break;

#    elif ANGLE_ENABLE_CGL
            impl = new rx::DisplayCGL(state);
            break;

#    elif defined(ANGLE_PLATFORM_LINUX)
#        if defined(ANGLE_USE_GBM) || defined(ANGLE_USE_WAYLAND)
            if (platformType == 0)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
            if (platformType == EGL_PLATFORM_GBM_KHR)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
#        endif
            if (deviceType == EGL_PLATFORM_ANGLE_DEVICE_TYPE_EGL_ANGLE)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
#        if defined(ANGLE_USE_X11)
            if (platformType == EGL_PLATFORM_X11_EXT)
            {
                impl = rx::CreateGLXDisplay(state);
                break;
            }
#        endif
#        if defined(ANGLE_USE_WAYLAND)
            if (platformType == EGL_PLATFORM_WAYLAND_EXT)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
#        endif
            if (platformType == EGL_PLATFORM_SURFACELESS_MESA)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
            break;

#    elif defined(ANGLE_PLATFORM_ANDROID)
            // No GL support on this platform, fail display creation.
            impl = nullptr;
            break;

#    else
#        error Unsupported OpenGL platform.
#    endif
#else
            // No display available
            UNREACHABLE();
            break;

#endif  // defined(ANGLE_ENABLE_OPENGL)

        case EGL_PLATFORM_ANGLE_TYPE_OPENGLES_ANGLE:
#if defined(ANGLE_ENABLE_OPENGL)
#    if defined(ANGLE_PLATFORM_WINDOWS)
            impl = new rx::DisplayWGL(state);
#    elif defined(ANGLE_PLATFORM_LINUX)
#        if defined(ANGLE_USE_GBM) || defined(ANGLE_USE_WAYLAND)
            if (platformType == 0)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
            if (platformType == EGL_PLATFORM_GBM_KHR)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
#        endif
            if (deviceType == EGL_PLATFORM_ANGLE_DEVICE_TYPE_EGL_ANGLE)
            {
                impl = new rx::DisplayEGL(state);
                break;
            }
            else
            {
#        if defined(ANGLE_USE_X11)
                if (platformType == EGL_PLATFORM_X11_EXT)
                {
                    impl = rx::CreateGLXDisplay(state);
                    break;
                }
#        endif
#        if defined(ANGLE_USE_WAYLAND)
                if (platformType == EGL_PLATFORM_WAYLAND_EXT)
                {
                    impl = new rx::DisplayEGL(state);
                    break;
                }
#        endif
                if (platformType == EGL_PLATFORM_SURFACELESS_MESA)
                {
                    impl = new rx::DisplayEGL(state);
                    break;
                }
            }
#    elif defined(ANGLE_PLATFORM_ANDROID)
            impl = new rx::DisplayAndroid(state);
#    else
            // No GLES support on this platform, fail display creation.
            impl = nullptr;
#    endif
#endif  // defined(ANGLE_ENABLE_OPENGL)
            break;

        case EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE:
#if defined(ANGLE_ENABLE_VULKAN)
#    if defined(ANGLE_USE_VULKAN_NULL_DISPLAY)
            if (rx::IsVulkanNullDisplayAvailable())
            {
                impl = rx::CreateVulkanNullDisplay(state);
            }
            break;
#    elif defined(ANGLE_PLATFORM_WINDOWS)
            if (rx::IsVulkanWin32DisplayAvailable())
            {
                impl = rx::CreateVulkanWin32Display(state);
            }
            break;
#    elif defined(ANGLE_PLATFORM_LINUX)
#        if defined(ANGLE_USE_GBM)
            if (platformType == EGL_PLATFORM_GBM_KHR && rx::IsVulkanGbmDisplayAvailable())
            {
                impl = rx::CreateVulkanGbmDisplay(state);
                break;
            }
#        endif
#        if defined(ANGLE_USE_X11)
            if (platformType == EGL_PLATFORM_X11_EXT && rx::IsVulkanXcbDisplayAvailable())
            {
                impl = rx::CreateVulkanXcbDisplay(state);
                break;
            }
#        endif
#        if defined(ANGLE_USE_WAYLAND)
            if (platformType == EGL_PLATFORM_WAYLAND_EXT && rx::IsVulkanWaylandDisplayAvailable())
            {
                impl = rx::CreateVulkanWaylandDisplay(state);
                break;
            }
#        endif
            if (platformType == EGL_PLATFORM_SURFACELESS_MESA &&
                rx::IsVulkanOffscreenDisplayAvailable())
            {
                impl = rx::CreateVulkanOffscreenDisplay(state);
                break;
            }
#        if defined(ANGLE_USE_VULKAN_DISPLAY)
            if (platformType == EGL_PLATFORM_VULKAN_DISPLAY_MODE_SIMPLE_ANGLE &&
                rx::IsVulkanSimpleDisplayAvailable())
            {
                impl = rx::CreateVulkanSimpleDisplay(state);
            }
            else if (platformType == EGL_PLATFORM_VULKAN_DISPLAY_MODE_HEADLESS_ANGLE &&
                     rx::IsVulkanHeadlessDisplayAvailable())
            {
                impl = rx::CreateVulkanHeadlessDisplay(state);
            }
            else if (rx::IsVulkanOffscreenDisplayAvailable())
            {
                impl = rx::CreateVulkanOffscreenDisplay(state);
            }
            else
            {
                // Not supported creation type on vulkan display, fail display creation.
                impl = nullptr;
            }
#        endif
            break;
#    elif defined(ANGLE_PLATFORM_ANDROID)
            if (rx::IsVulkanAndroidDisplayAvailable())
            {
                impl = rx::CreateVulkanAndroidDisplay(state);
            }
            break;
#    elif defined(ANGLE_PLATFORM_FUCHSIA)
            if (rx::IsVulkanFuchsiaDisplayAvailable())
            {
                impl = rx::CreateVulkanFuchsiaDisplay(state);
            }
            break;
#    elif defined(ANGLE_PLATFORM_APPLE)
            if (rx::IsVulkanMacDisplayAvailable())
            {
                impl = rx::CreateVulkanMacDisplay(state);
            }
            break;
#    else
#        error Unsupported Vulkan platform.
#    endif
#else
            // Vulkan isn't available
            break;
#endif  // defined(ANGLE_ENABLE_VULKAN)

        case EGL_PLATFORM_ANGLE_TYPE_METAL_ANGLE:
#if defined(ANGLE_ENABLE_METAL)
            if (rx::IsMetalDisplayAvailable())
            {
                impl = rx::CreateMetalDisplay(state);
                break;
            }
#endif
            // Metal isn't available.
            break;

        case EGL_PLATFORM_ANGLE_TYPE_WEBGPU_ANGLE:
#if defined(ANGLE_ENABLE_WGPU)
            impl = rx::CreateWgpuDisplay(state);
#endif  // defined(ANGLE_ENABLE_WGPU)
        // WebGPU isn't available.
            break;

        case EGL_PLATFORM_ANGLE_TYPE_NULL_ANGLE:
#if defined(ANGLE_ENABLE_NULL)
            impl = new rx::DisplayNULL(state);
            break;
#else
            // No display available
            UNREACHABLE();
            break;
#endif  // defined(ANGLE_ENABLE_NULL)

        default:
            UNREACHABLE();
            break;
    }

    return impl;
}

void Display_logError(angle::PlatformMethods *platform, const char *errorMessage)
{
    gl::Trace(gl::LOG_ERR, errorMessage);
}

void Display_logWarning(angle::PlatformMethods *platform, const char *warningMessage)
{
    gl::Trace(gl::LOG_WARN, warningMessage);
}

void Display_logInfo(angle::PlatformMethods *platform, const char *infoMessage)
{
    // Uncomment to get info spam
#if defined(ANGLE_ENABLE_DEBUG_TRACE)
    gl::Trace(gl::LOG_INFO, infoMessage);
#endif
}

const std::vector<std::string> EGLStringArrayToStringVector(const char **ary)
{
    std::vector<std::string> vec;
    if (ary != nullptr)
    {
        for (; *ary != nullptr; ANGLE_UNSAFE_TODO(ary++))
        {
            vec.push_back(std::string(*ary));
        }
    }
    return vec;
}

void ANGLESetDefaultDisplayPlatform(angle::EGLDisplayType display)
{
    angle::PlatformMethods *platformMethods = ANGLEPlatformCurrent();

    ANGLEResetDisplayPlatform(display);
    platformMethods->logError   = Display_logError;
    platformMethods->logWarning = Display_logWarning;
    platformMethods->logInfo    = Display_logInfo;
}

void UpdateAttribsFromEnvironment(AttributeMap &attribMap)
{
    EGLAttrib displayType =
        attribMap.get(EGL_PLATFORM_ANGLE_TYPE_ANGLE, EGL_PLATFORM_ANGLE_TYPE_DEFAULT_ANGLE);
    if (displayType == EGL_PLATFORM_ANGLE_TYPE_DEFAULT_ANGLE)
    {
        displayType = GetDisplayTypeFromEnvironment();
        attribMap.insert(EGL_PLATFORM_ANGLE_TYPE_ANGLE, displayType);
    }
    EGLAttrib deviceType = attribMap.get(EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE, 0);
    if (deviceType == 0)
    {
        deviceType = GetDeviceTypeFromEnvironment();
        attribMap.insert(EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE, deviceType);
    }
    EGLAttrib platformType = attribMap.get(EGL_PLATFORM_ANGLE_NATIVE_PLATFORM_TYPE_ANGLE, 0);
    if (platformType == 0)
    {
        platformType = GetPlatformTypeFromEnvironment();
        attribMap.insert(EGL_PLATFORM_ANGLE_NATIVE_PLATFORM_TYPE_ANGLE, platformType);
    }
}

static constexpr uint32_t kScratchBufferLifetime = 64u;

class [[nodiscard]] ScopedResetThreadContextOnError : angle::NonCopyable
{
  public:
    ScopedResetThreadContextOnError(Thread *thread, bool resetOnError)
        : mThread(thread), mResetOnError(resetOnError)
    {}

    ~ScopedResetThreadContextOnError()
    {
        if (mResetOnError)
        {
            mThread->setCurrent(nullptr);
        }
    }

    // No error, so reset won't happen
    void success() { mResetOnError = false; }

  private:
    Thread *mThread;
    bool mResetOnError;
};

template <typename T>
std::string GenerateExtensionsString(const T &extensions)
{
    std::vector<std::string> extensionsVector = extensions.getStrings();

    std::ostringstream stream;
    std::copy(extensionsVector.begin(), extensionsVector.end(),
              std::ostream_iterator<std::string>(stream, " "));
    return stream.str();
}

}  // anonymous namespace

SyncSet::SyncSet() : mHandleAllocator(gl::IMPLEMENTATION_MAX_OBJECT_HANDLES) {}

SyncSet::~SyncSet()
{
    clearPools();
}

Error SyncSet::createSync(const ThreadSafeDisplay *display,
                          const gl::Context *currentContext,
                          EGLenum type,
                          const AttributeMap &attribs,
                          Sync **outSync)
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    SyncID id;
    if (!mHandleAllocator.allocate(&id.value))
    {
        return Error(EGL_BAD_ALLOC, gl::err::kHandleExhaustion);
    }

    std::unique_ptr<Sync> sync;

    SyncPool &pool = mSyncPools[type];
    if (!pool.empty())
    {
        sync = std::move(pool.back());
        pool.pop_back();
    }
    else
    {
        sync.reset(new Sync(display->getImplementation(), type));
    }

    Error err = sync->initialize(display, currentContext, id, attribs);
    if (err.isError())
    {
        mHandleAllocator.release(id.value);
        sync->onDestroy(display);
        return err;
    }

    // The sync is now owned by the sync map.
    sync->addRef();
    *outSync = sync.release();
    mSyncMap.insert(std::pair(id.value, *outSync));

    return NoError();
}

ScopedSyncRef SyncSet::getSync(ThreadSafeDisplay *display, SyncID syncID) const
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    auto iter = mSyncMap.find(syncID.value);
    if (iter != mSyncMap.end())
    {
        return ScopedSyncRef(display, iter->second);
    }
    return ScopedSyncRef();
}

Sync *SyncSet::removeSync(SyncID syncID)
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    auto iter = mSyncMap.find(syncID.value);
    if (iter == mSyncMap.end())
    {
        return nullptr;
    }

    mHandleAllocator.release(syncID.value);
    Sync *sync = iter->second;
    mSyncMap.erase(iter);
    return sync;
}

void SyncSet::releaseSync(const ThreadSafeDisplay *display, Sync *sync)
{
    if (sync == nullptr)
    {
        return;
    }
    if (sync->releaseRef())
    {
        releaseSyncImpl(display, sync);
    }
}

void SyncSet::releaseSyncImpl(const ThreadSafeDisplay *display, Sync *sync)
{
    std::unique_ptr<Sync> uniqueSync(sync);
    uniqueSync->onDestroy(display);

    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    SyncPool &pool = mSyncPools[uniqueSync->getType()];
    if (pool.size() < kMaxSyncPoolSizePerType)
    {
        pool.push_back(std::move(uniqueSync));
    }
}

void SyncSet::invalidateAllSyncs()
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    mInvalidSyncMap.insert(mSyncMap.begin(), mSyncMap.end());
    mSyncMap.clear();
}

void SyncSet::destroyAllInvalidSyncs(Display *display)
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    while (!mInvalidSyncMap.empty())
    {
        auto iter = mInvalidSyncMap.begin();
        mHandleAllocator.release(iter->first);
        Sync *sync = iter->second;
        mInvalidSyncMap.erase(iter);

        if (sync->releaseRef())
        {
            sync->onDestroy(display);
            delete sync;
        }
    }
}

void SyncSet::clearPools()
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    mSyncPools.clear();
}

// ScratchBuffers implementation:
angle::ScratchBuffer ScratchBuffers::requestScratchBuffer()
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    if (!mScratchBuffers.empty())
    {
        angle::ScratchBuffer buffer = std::move(mScratchBuffers.back());
        mScratchBuffers.pop_back();
        return buffer;
    }

    return angle::ScratchBuffer(kScratchBufferLifetime);
}

void ScratchBuffers::returnScratchBuffer(angle::ScratchBuffer scratchBuffer)
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    mScratchBuffers.push_back(std::move(scratchBuffer));
}

void ScratchBuffers::tick()
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    for (angle::ScratchBuffer &scratchBuffer : mScratchBuffers)
    {
        scratchBuffer.tick();
    }
}

void ScratchBuffers::clear()
{
    std::lock_guard<angle::SimpleMutex> lock(mMutex);
    mScratchBuffers.clear();
    mScratchBuffers.shrink_to_fit();
}

// DisplayState
DisplayState::DisplayState(EGLNativeDisplayType nativeDisplayId)
    : label(nullptr),
      displayId(nativeDisplayId),
      singleThreadPool(nullptr),
      multiThreadPool(nullptr),
      deviceLost(false)
{}

DisplayState::~DisplayState() {}

void DisplayState::notifyDeviceLost() const
{
    // Notify all contexts and surfaces that the device has been lost. This needs to be protected by
    // contextMap lock so that it is set atomically. This is the only place it gets set to true.
    contextMap.notifyDeviceLost(&deviceLost);
}

// ThreadSafeDisplay implementation:
void ThreadSafeDisplay::setLabel(EGLLabelKHR label)
{
    mState.label.store(label, std::memory_order_relaxed);
}

EGLLabelKHR ThreadSafeDisplay::getLabel() const
{
    return mState.label.load(std::memory_order_relaxed);
}

bool ThreadSafeDisplay::isInitialized() const
{
    return (mRefCount.load(std::memory_order_acquire) & kInitializedBit) != 0;
}

bool ThreadSafeDisplay::isTerminating() const
{
    return (mRefCount.load(std::memory_order_acquire) & kTerminatingBit) != 0;
}

bool ThreadSafeDisplay::isInitializedAndNotTerminating() const
{
    // A single load ensures the initialized and terminating bits are observed as a consistent
    // pair.  With two separate atomics, a reader could load an already-stale initialized flag and
    // then observe the terminating bit after terminate() cleared it, reporting a state that never
    // existed.
    constexpr uint32_t kMask = kInitializedBit | kTerminatingBit;
    return (mRefCount.load(std::memory_order_acquire) & kMask) == kInitializedBit;
}

void ThreadSafeDisplay::setInitialized()
{
    // Read-modify-write rather than a plain store: the reference count bits in the same word may
    // be concurrently modified by other threads.
    mRefCount.fetch_or(kInitializedBit, std::memory_order_release);
}

void ThreadSafeDisplay::setUninitialized()
{
    mRefCount.fetch_and(~kInitializedBit, std::memory_order_release);
}

bool ThreadSafeDisplay::isDeviceLost() const
{
    ASSERT(isInitialized());
    return mState.deviceLost.load(std::memory_order_relaxed);
}

ScopedSyncRef ThreadSafeDisplay::getSync(egl::SyncID syncID) const
{
    // Looking up a sync does not modify the display, but the returned ScopedSyncRef releases the
    // sync through ThreadSafeDisplay::releaseSync(), which does.
    return mSyncSet.getSync(const_cast<ThreadSafeDisplay *>(this), syncID);
}

bool ThreadSafeDisplay::isValidSync(SyncID syncID) const
{
    return getSync(syncID).get() != nullptr;
}

ScopedSurfaceRef ThreadSafeDisplay::getSurfaceRef(egl::SurfaceID surfaceID) const
{
    return mState.surfaceMap.getSurfaceRef(this, surfaceID);
}

ScopedSurfaceLockAndRef ThreadSafeDisplay::getSurface(egl::SurfaceID surfaceID) const
{
    return mState.surfaceMap.getSurface(this, surfaceID);
}

Error ThreadSafeDisplay::destroySurfaceImpl(Surface *surface)
{
    if (surface->getType() == EGL_WINDOW_BIT)
    {
        WindowSurfaceMap *windowSurfaces = GetWindowSurfaces();
        ASSERT(windowSurfaces);

        bool surfaceRemoved = false;
        for (WindowSurfaceMap::iterator iter = windowSurfaces->begin();
             iter != windowSurfaces->end(); iter++)
        {
            if (iter->second == surface)
            {
                windowSurfaces->erase(iter);
                surfaceRemoved = true;
                break;
            }
        }

        ASSERT(surfaceRemoved);
    }

    ANGLE_TRY(surface->releaseRef(this));
    return NoError();
}

Error ThreadSafeDisplay::destroySurface(Surface *surface)
{
    bool surfaceFound = mState.surfaceMap.erase(surface->id());
    ASSERT(surfaceFound);
    return destroySurfaceImpl(surface);
}

ScopedImageRef ThreadSafeDisplay::getImageRef(egl::ImageID imageID) const
{
    return mState.imageMap.getImageRef(this, imageID);
}

Error ThreadSafeDisplay::validateImageClientBuffer(const gl::Context *context,
                                                   EGLenum target,
                                                   EGLClientBuffer clientBuffer,
                                                   const egl::AttributeMap &attribs) const
{
    return mThreadSafeImpl->validateImageClientBuffer(context, target, clientBuffer, attribs);
}

Image *ThreadSafeDisplay::removeImage(egl::ImageID imageID)
{
    return mState.imageMap.removeImage(imageID);
}

void ThreadSafeDisplay::releaseImage(Image *image) const
{
    if (image != nullptr && image->releaseRef())
    {
        // Need AddRefLock because there may be ContextMutex destruction.
        ScopedContextMutexAddRefLock lock(image->getContextMutex());
        image->destroy(this);
    }
}

void ThreadSafeDisplay::releaseImageHandle(egl::ImageID imageID) const
{
    mState.imageMap.releaseHandle(imageID);
}

Error ThreadSafeDisplay::createStream(const AttributeMap &attribs, Stream **outStream)
{
    ASSERT(isInitialized());
    ASSERT(outStream != nullptr);

    Stream *stream = new Stream(this, attribs);

    // Hand the handle out before publishing the stream: once it is in the set, another thread
    // may remove and destroy it.
    *outStream = stream;
    mStreamSet.insert(stream);

    return NoError();
}

ScopedStreamRef ThreadSafeDisplay::getStreamRef(Stream *stream) const
{
    return mStreamSet.getStreamRef(this, stream);
}

Stream *ThreadSafeDisplay::removeStream(Stream *stream)
{
    return mStreamSet.removeStream(stream);
}

void ThreadSafeDisplay::releaseStream(Stream *stream) const
{
    if (stream != nullptr && stream->releaseRef())
    {
        // Need AddRefLock because there may be ContextMutex destruction.
        ScopedContextMutexAddRefLock lock(stream->getContextMutex());
        stream->destroy(this);
    }
}

void ThreadSafeDisplay::releaseSync(Sync *sync)
{
    mSyncSet.releaseSync(this, sync);
}

Sync *ThreadSafeDisplay::removeSync(egl::SyncID syncID)
{
    return mSyncSet.removeSync(syncID);
}

Error ThreadSafeDisplay::createSync(const gl::Context *currentContext,
                                    EGLenum type,
                                    const AttributeMap &attribs,
                                    Sync **outSync)
{
    ASSERT(isInitialized());

    if (mThreadSafeImpl->testDeviceLost())
    {
        ANGLE_TRY(restoreLostDevice());
    }

    return mSyncSet.createSync(this, currentContext, type, attribs, outSync);
}

Error ThreadSafeDisplay::restoreLostDevice() const
{
    // If reset notifications have been requested, application must delete all contexts first
    if (mState.contextMap.isResetNotificationEnabled())
    {
        return egl::Error(EGL_CONTEXT_LOST);
    }
    return mThreadSafeImpl->restoreLostDevice(this);
}

bool ThreadSafeDisplay::isValidContext(const gl::ContextID contextID) const
{
    return mState.contextMap.find(contextID) != nullptr;
}

ScopedContextRef ThreadSafeDisplay::getContextRef(gl::ContextID contextID) const
{
    // Looking up a context does not modify the display, but the returned ScopedContextRef releases
    // the context through ThreadSafeDisplay::releaseContextRef(), which may.
    return mState.contextMap.getContextRef(const_cast<ThreadSafeDisplay *>(this), contextID);
}

std::vector<ScopedContextRef> ThreadSafeDisplay::getContextRefs() const
{
    // Looking up contexts does not modify the display, but the returned ScopedContextRefs release
    // the contexts through ThreadSafeDisplay::releaseContextRef(), which may.
    return mState.contextMap.getContextRefs(const_cast<ThreadSafeDisplay *>(this));
}

Error ThreadSafeDisplay::releaseContextRef(gl::Context *context)
{
    if (!mState.contextMap.releaseRef(context))
    {
        return NoError();
    }

    // That was the last reference to a destroyed context, which is therefore not current on any
    // thread.  The context was removed from the context map, so no other thread can access it
    // anymore.
    // Need AddRefLock because there may be ContextMutex destruction.
    ScopedContextMutexAddRefLock lock(context->getContextMutex());
    return destroyContextImpl(context);
}

void ThreadSafeDisplay::runPendingInternalCleanup() const
{
    if (mPendingInternalCleanup.exchange(false, std::memory_order_acq_rel))
    {
        Display *display = const_cast<Display *>(static_cast<const Display *>(this));
        ScopedDisplayLockAndRef lockAndRef(*display);
        (void)display->terminate(nullptr, Display::TerminateReason::InternalCleanup);
    }
}

// Note that ANGLE support on Ozone platform is limited. Our preferred support Matrix for
// EGL_ANGLE_platform_angle on Linux and Ozone/Linux/Fuchsia platforms should be the following:
//
// |--------------------------------------------------------|
// | ANGLE type | DEVICE type |  PLATFORM type   | Display  |
// |--------------------------------------------------------|
// |   OPENGL   |     EGL     |       ANY        |   EGL    |
// |   OPENGL   |   HARDWARE  |     X11_EXT      |   GLX    |
// |  OPENGLES  |   HARDWARE  |     X11_EXT      |   GLX    |
// |  OPENGLES  |     EGL     |       ANY        |   EGL    |
// |   VULKAN   |   HARDWARE  |     X11_EXT      |  VkXcb   |
// |   VULKAN   | SWIFTSHADER |     X11_EXT      |  VkXcb   |
// |  OPENGLES  |   HARDWARE  | SURFACELESS_MESA |   EGL*   |
// |  OPENGLES  |   HARDWARE  |    DEVICE_EXT    |   EGL    |
// |   VULKAN   |   HARDWARE  | SURFACELESS_MESA | VkBase** |
// |   VULKAN   | SWIFTSHADER | SURFACELESS_MESA | VkBase** |
// |--------------------------------------------------------|
//
// * No surfaceless support yet.
// ** Not implemented yet.
//
// |-----------------------------------------------|
// |   OS    | BUILD type |  Default PLATFORM type |
// |-----------------------------------------------|
// |  Linux  |    X11     |        X11_EXT         |
// |  Linux  |   Ozone    |    SURFACELESS_MESA    |
// | Fuchsia |   Ozone    |        FUCHSIA***      |
// |-----------------------------------------------|
//
// *** Chosen implicitly. No EGLAttrib available.
//
// For more details, please refer to
// https://docs.google.com/document/d/1XjHiDZQISq1AMrg_l1TX1_kIKvDpU76hidn9i4cAjl8/edit?disco=AAAAJl9V_YY
//
// static
Display *Display::GetDisplayFromNativeDisplay(EGLenum platform,
                                              EGLNativeDisplayType nativeDisplay,
                                              const AttributeMap &attribMap)
{
    Display *display = nullptr;

    AttributeMap updatedAttribMap(attribMap);
    UpdateAttribsFromEnvironment(updatedAttribMap);

    const EGLAttrib powerPreference =
        updatedAttribMap.get(EGL_POWER_PREFERENCE_ANGLE, EGL_LOW_POWER_ANGLE);
    const EGLAttrib platformANGLEType =
        updatedAttribMap.get(EGL_PLATFORM_ANGLE_TYPE_ANGLE, EGL_PLATFORM_ANGLE_TYPE_DEFAULT_ANGLE);
    const EGLAttrib deviceIdHigh = updatedAttribMap.get(EGL_PLATFORM_ANGLE_DEVICE_ID_HIGH_ANGLE, 0);
    const EGLAttrib deviceIdLow  = updatedAttribMap.get(EGL_PLATFORM_ANGLE_DEVICE_ID_LOW_ANGLE, 0);
    const EGLAttrib displayKey   = updatedAttribMap.get(EGL_PLATFORM_ANGLE_DISPLAY_KEY_ANGLE, 0);
    const EGLAttrib enabledFeatureOverrides =
        updatedAttribMap.get(EGL_FEATURE_OVERRIDES_ENABLED_ANGLE, 0);
    const EGLAttrib disabledFeatureOverrides =
        updatedAttribMap.get(EGL_FEATURE_OVERRIDES_DISABLED_ANGLE, 0);
    const EGLAttrib disableAllNonOverriddenFeatures =
        updatedAttribMap.get(EGL_FEATURE_ALL_DISABLED_ANGLE, 0);
    const EGLAttrib nativePlatformType = GetPlatformTypeFromAttribs(platform, updatedAttribMap);
    const EGLAttrib x11VisualID        = updatedAttribMap.get(EGL_X11_VISUAL_ID_ANGLE, 0);
    const EGLAttrib vulkanDeviceUUID =
        updatedAttribMap.get(EGL_PLATFORM_ANGLE_VULKAN_DEVICE_UUID_ANGLE, 0);
    const EGLAttrib vulkanDriverUUID =
        updatedAttribMap.get(EGL_PLATFORM_ANGLE_VULKAN_DRIVER_UUID_ANGLE, 0);
    const EGLAttrib vulkanDriverID =
        updatedAttribMap.get(EGL_PLATFORM_ANGLE_VULKAN_DRIVER_ID_ANGLE, 0);
    const ANGLEPlatformDisplay combinedDisplayKey(
        nativeDisplay, powerPreference, platformANGLEType, deviceIdHigh, deviceIdLow, displayKey,
        nativePlatformType, x11VisualID, vulkanDeviceUUID, vulkanDriverUUID, vulkanDriverID,
        enabledFeatureOverrides, disabledFeatureOverrides, disableAllNonOverriddenFeatures);

    display = GetANGLEPlatformDisplayMap()->getOrInsert(
        combinedDisplayKey, [platform, nativeDisplay]() -> Display * {
            if (!Display::isValidNativeDisplay(nativeDisplay))
            {
                return nullptr;
            }
            return new Display(platform, nativeDisplay, nullptr);
        });
    if (display == nullptr)
    {
        return nullptr;
    }
    // Apply new attributes if the display is not initialized yet.
    if (!display->initFromNativeDisplay(updatedAttribMap, nativePlatformType))
    {
        return nullptr;
    }

    return display;
}

// static
Display *Display::GetExistingDisplayFromNativeDisplay(EGLNativeDisplayType nativeDisplay)
{
    return GetANGLEPlatformDisplayMap()->get(nativeDisplay);
}

// static
Display *Display::GetDisplayFromDevice(Device *device, const AttributeMap &attribMap)
{
    Display *display = nullptr;

    ASSERT(Device::IsValidDevice(device));

    {
        // First see if this eglDevice is in use by a Display created using ANGLE platform
        display = GetANGLEPlatformDisplayMap()->getDisplayFromDevice(device);
    }

    if (display == nullptr)
    {
        // Next see if this eglDevice is in use by a Display created using the DEVICE platform
        display = GetDevicePlatformDisplayMap()->getOrInsert(
            device, [&]() -> Display * { return new Display(EGL_PLATFORM_DEVICE_EXT, 0, device); });
    }

    // Apply new attributes if the display is not initialized yet.
    display->initFromDevice(device, attribMap);

    return display;
}

Display::Display(EGLenum platform, EGLNativeDisplayType displayId, Device *eglDevice)
    : ThreadSafeDisplay(displayId, eglDevice),
      mImplementation(nullptr),
      mGPUSwitchedBinding(this, kGPUSwitchedSubjectIndex),
      mAttributeMap(),
      mSurface(nullptr),
      mPlatform(platform),
      mManagersMutex(nullptr),
      mTextureManager(nullptr),
      mSemaphoreManager(nullptr),
      mMemoryShaderCache(mBlobCache),
      mGlobalTextureShareGroupUsers(0),
      mGlobalSemaphoreShareGroupUsers(0)
{}

Display::~Display()
{
    switch (mPlatform)
    {
        case EGL_PLATFORM_ANGLE_ANGLE:
        case EGL_PLATFORM_GBM_KHR:
        case EGL_PLATFORM_WAYLAND_EXT:
        case EGL_PLATFORM_SURFACELESS_MESA:
        {
            GetANGLEPlatformDisplayMap()->eraseDisplay(this);
            break;
        }
        case EGL_PLATFORM_DEVICE_EXT:
        {
            GetDevicePlatformDisplayMap()->erase(mDevice.get());
            break;
        }
        default:
        {
            UNREACHABLE();
        }
    }

    // Only delete the Device that this display created in initialize().  The Device of an
    // EGL_PLATFORM_DEVICE_EXT display is created externally with eglCreateDeviceANGLE(), and the
    // application may have already released it with eglReleaseDeviceANGLE(), so it must not be
    // dereferenced here.
    Device *device = mDevice.get();
    mDevice.reset(DisplayInitKey{});
    if (mPlatform != EGL_PLATFORM_DEVICE_EXT)
    {
        ASSERT(device == nullptr || device->getOwningDisplay() == this);
        delete device;
    }

    SafeDelete(mImplementation);
}

void Display::onSubjectStateChange(angle::SubjectIndex index, angle::SubjectMessage message)
{
    ASSERT(index == kGPUSwitchedSubjectIndex);
    ASSERT(message == angle::SubjectMessage::SubjectChanged);
    mVendorString.set(DisplayDynamicStringKey{}, generateVendorString());
}

void Display::setupDisplayPlatform(rx::DisplayImpl *impl)
{
    ASSERT(!isInitialized());
    ASSERT(impl != nullptr);
    mDisplayMutex.assertLocked();

    SafeDelete(mImplementation);
    mImplementation = impl;

    mThreadSafeImpl = impl->getThreadSafeDisplayImpl();

    // TODO(anglebug.com/42265835): Remove PlatformMethods.
    const angle::PlatformMethods *platformMethods =
        reinterpret_cast<const angle::PlatformMethods *>(
            mAttributeMap.get(EGL_PLATFORM_ANGLE_PLATFORM_METHODS_ANGLEX, 0));
    if (platformMethods != nullptr)
    {
        *ANGLEPlatformCurrent() = *platformMethods;
    }
    else
    {
        ANGLESetDefaultDisplayPlatform(this);
    }

    const char **featuresForceEnabled =
        reinterpret_cast<const char **>(mAttributeMap.get(EGL_FEATURE_OVERRIDES_ENABLED_ANGLE, 0));
    const char **featuresForceDisabled =
        reinterpret_cast<const char **>(mAttributeMap.get(EGL_FEATURE_OVERRIDES_DISABLED_ANGLE, 0));
    mState.featureOverrides.enabled  = EGLStringArrayToStringVector(featuresForceEnabled);
    mState.featureOverrides.disabled = EGLStringArrayToStringVector(featuresForceDisabled);
    mState.featureOverrides.allDisabled =
        static_cast<bool>(mAttributeMap.get(EGL_FEATURE_ALL_DISABLED_ANGLE, 0));

    // Take the UUIDs by value here, while eglGetPlatformDisplay is still
    // running.  The backend consults them from eglInitialize, by which time the
    // caller is free to have released the buffers the attributes point to.
    mState.vulkanDeviceUUID = EGLAttribToOptionalVulkanUUID(
        mAttributeMap.get(EGL_PLATFORM_ANGLE_VULKAN_DEVICE_UUID_ANGLE, 0));
    mState.vulkanDriverUUID = EGLAttribToOptionalVulkanUUID(
        mAttributeMap.get(EGL_PLATFORM_ANGLE_VULKAN_DRIVER_UUID_ANGLE, 0));

    mImplementation->addObserver(&mGPUSwitchedBinding);
}

void Display::initFromDevice(Device *device, const AttributeMap &attribMap)
{
    std::lock_guard<angle::SimpleMutex> lock(mDisplayMutex);
    if (!isInitialized())
    {
        setAttributes(attribMap);
        rx::DisplayImpl *impl = CreateDisplayFromDevice(device, getState());
        setupDisplayPlatform(impl);
    }
}

bool Display::initFromNativeDisplay(const AttributeMap &attribMap,
                                    const EGLAttrib nativePlatformType)
{
    std::lock_guard<angle::SimpleMutex> lock(mDisplayMutex);
    if (!isInitialized())
    {
        setAttributes(attribMap);

        EGLAttrib displayType = mAttributeMap.get(EGL_PLATFORM_ANGLE_TYPE_ANGLE);
        EGLAttrib deviceType  = mAttributeMap.get(EGL_PLATFORM_ANGLE_DEVICE_TYPE_ANGLE);
        rx::DisplayImpl *impl =
            CreateDisplayFromAttribs(displayType, deviceType, nativePlatformType, getState());
        if (impl == nullptr)
        {
            // No valid display implementation for these attributes
            return false;
        }

#if defined(ANGLE_USE_ANDROID_TLS_SLOT)
        angle::gUseAndroidOpenGLTlsSlot = displayType == EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE;
#endif  // defined(ANGLE_PLATFORM_ANDROID)

        setupDisplayPlatform(impl);
    }
    return true;
}

Error Display::initialize()
{
    mDisplayMutex.assertLocked();
    ASSERT(!isTerminating());

    mTerminatedByApi = false;

#if defined(ANGLE_USE_PERFETTO)
    // ANGLE's track event categories must be registered with Perfetto.
    MaybeInitializePerfetto();
#endif

    gl::InitializeDebugMutexIfNeeded();

    angle::SetGlobalDebugAnnotator();

    ANGLE_TRACE_EVENT0("gpu.angle", "egl::Display::initialize");

    if (isInitialized())
    {
        return NoError();
    }

    ASSERT(mImplementation != nullptr);
    mImplementation->setBlobCache(&mBlobCache);

    // Enable shader caching if debug layers are turned on. This allows us to test that shaders are
    // properly saved & restored on all platforms. The cache won't allocate space until it's used
    // and will be ignored entirely if the application / system sets it's own cache functions.
    if (rx::ShouldUseDebugLayers(mAttributeMap))
    {
        mBlobCache.resize(1024 * 1024);
    }

    Error error = mImplementation->initialize(this);
    if (error.isError())
    {
        // Log extended error message here
        ERR() << "ANGLE Display::initialize error " << error.getID() << ": " << error.getMessage();
        return error;
    }

    const DisplayInitKey initKey{};

    mCaps.set(initKey, mImplementation->getCaps());

    ConfigSet &configSet = mConfigSet.getMutable(initKey);
    configSet            = mImplementation->generateConfigs();
    if (configSet.size() == 0)
    {
        mImplementation->terminate();
        return egl::Error(EGL_NOT_INITIALIZED, "No configs were generated.");
    }

    // OpenGL ES1 is implemented in the frontend, explicitly add ES1 support to all configs
    for (auto &config : configSet)
    {
        // TODO(geofflang): Enable the conformant bit once we pass enough tests
        // config.second.conformant |= EGL_OPENGL_ES_BIT;

        config.second.renderableType |= EGL_OPENGL_ES_BIT;
    }

    angle::FrontendFeatures &frontendFeatures = mFrontendFeatures.getMutable(initKey);
    frontendFeatures.reset();
    rx::ApplyFeatureOverrides(&frontendFeatures, mState.featureOverrides);
    if (!mState.featureOverrides.allDisabled)
    {
        initializeFrontendFeatures(&frontendFeatures);
    }

    angle::FeatureList features;
    frontendFeatures.populateFeatureList(&features);
    mImplementation->populateFeatureList(&features);
    mFeatures.set(initKey, std::move(features));

    DisplayExtensions displayExtensions = generateDisplayExtensions();
    mDisplayExtensionString.set(initKey, GenerateExtensionsString(displayExtensions));
    mDisplayExtensions.set(initKey, std::move(displayExtensions));

    mVendorString.set(DisplayDynamicStringKey{}, generateVendorString());
    mVersionString.set(initKey, mImplementation->getVersionString(true));
    mClientAPIString.set(initKey, "OpenGL_ES");
    // Match the GL_RENDERER string of non-WebGL contexts, which include the full backend version.
    mRendererString.set(initKey, generateRendererString(true));

    // Populate the Display's EGLDeviceEXT if the Display wasn't created using one
    if (mPlatform == EGL_PLATFORM_DEVICE_EXT)
    {
        // For EGL_PLATFORM_DEVICE_EXT, mDevice should always be populated using
        // an external device
        ASSERT(mDevice.get() != nullptr);
    }
    else if (GetClientExtensions().deviceQueryEXT)
    {
        std::unique_ptr<rx::DeviceImpl> impl(mImplementation->createDevice());
        ASSERT(impl);
        error = impl->initialize();
        if (error.isError())
        {
            ERR() << "Failed to initialize display because device creation failed: "
                  << error.getMessage();
            mFeatures.reset(initKey);
            mImplementation->terminate();
            return error;
        }
        // Don't leak Device memory.
        ASSERT(mDevice.get() == nullptr);
        mDevice.set(initKey, new Device(this, impl.release()));
    }
    else
    {
        mDevice.set(initKey, nullptr);
    }

    mState.singleThreadPool = angle::WorkerThreadPool::Create(angle::ThreadPoolType::Synchronous, 0,
                                                              ANGLEPlatformCurrent());
    mState.multiThreadPool = angle::WorkerThreadPool::Create(angle::ThreadPoolType::Asynchronous, 0,
                                                             ANGLEPlatformCurrent());

    if (kIsContextMutexEnabled)
    {
        ASSERT(mManagersMutex == nullptr);
        mManagersMutex = new ContextMutex();
        mManagersMutex->addRef();
    }

    setInitialized();

    return NoError();
}

Error Display::destroyInvalidEglObjects()
{
    ANGLE_TRY(mState.contextMap.destroyAllInvalidContexts(this));

    mState.imageMap.destroyAllInvalidImages(this);

    mStreamSet.destroyAllInvalidStreams(this);

    ANGLE_TRY(mState.surfaceMap.destroyAllInvalidSurfaces(this));

    mSyncSet.destroyAllInvalidSyncs(this);

    return NoError();
}

void Display::waitUntilUnreferenced(uint32_t expectedCount)
{
    mDisplayMutex.assertLocked();
    while ((mRefCount.load(std::memory_order_acquire) & kRefCountMask) > expectedCount)
    {
        std::this_thread::yield();
    }
}

Error Display::terminate(Thread *thread, TerminateReason terminateReason)
{
    mDisplayMutex.assertLocked();
    mPendingInternalCleanup = false;

    if (terminateReason == TerminateReason::Api)
    {
        mTerminatedByApi = true;
    }

    // All subsequent calls assume the display to be valid and terminated by app.
    // If it is not terminated, if it isn't initialized, early return.
    if (!mTerminatedByApi || !isInitialized())
    {
        return NoError();
    }

    ASSERT(!isTerminating());
    struct [[nodiscard]] ScopedTerminating
    {
        ScopedTerminating(Display *display) : mDisplay(display)
        {
            // std::memory_order_relaxed might be sufficient, but std::memory_order_release is used
            // for safety since terminate is not on a performance-critical path.
            mDisplay->mRefCount.fetch_or(kTerminatingBit, std::memory_order_release);
        }
        ~ScopedTerminating()
        {
            mDisplay->mRefCount.fetch_and(~kTerminatingBit, std::memory_order_release);
        }
        Display *mDisplay;
    } settingTerminating(this);

    // Wait until all outstanding references from other threads go away before proceeding.
    waitUntilUnreferenced(1);

    // EGL 1.5 Specification
    // 3.2 Initialization
    // Termination marks all EGL-specific resources, such as contexts and surfaces, associated
    // with the specified display for deletion. Handles to all such resources are invalid as
    // soon as eglTerminate returns. Cache EGL objects that are no longer valid.
    //
    // It is fairly common for apps to call eglTerminate while some contexts and/or surfaces are
    // still current on some thread. Since objects are refCounted, trying to destroy them right
    // away would only result in a decRef. We instead cache such invalid objects and use other
    // EGL entrypoints like eglReleaseThread or thread exit events (on the Android platform) to
    // perform the necessary cleanup.
    mState.imageMap.invalidateAll();

    mStreamSet.invalidateAll();

    mState.surfaceMap.invalidateAll();

    mSyncSet.invalidateAllSyncs();

    mState.contextMap.invalidateUnreferenced();

    if (!mState.contextMap.empty())
    {
        // There was at least 1 context that was current on some thread, early return.
        return NoError();
    }

    // The global texture and semaphore managers should be deleted with the last context that uses
    // it.
    ASSERT(mGlobalTextureShareGroupUsers == 0 && mTextureManager == nullptr);
    ASSERT(mGlobalSemaphoreShareGroupUsers == 0 && mSemaphoreManager == nullptr);

    if (mManagersMutex != nullptr)
    {
        mManagersMutex->release();
        mManagersMutex = nullptr;
    }

    // Clean up all invalid objects
    ANGLE_TRY(destroyInvalidEglObjects());

    mSyncSet.clearPools();

    mConfigSet.reset(DisplayInitKey{});
    mFeatures.reset(DisplayInitKey{});

    Device *device = mDevice.get();
    // Displays own the Device that they created in initialize(), except EGL_PLATFORM_DEVICE_EXT
    // displays, whose Device is created externally with eglCreateDeviceANGLE() and has no owner.
    ASSERT(device == nullptr ||
           device->getOwningDisplay() == (mPlatform == EGL_PLATFORM_DEVICE_EXT ? nullptr : this));
    if (device != nullptr && device->getOwningDisplay() == this)
    {
        // Don't delete the device if it was created externally using eglCreateDeviceANGLE
        // We also shouldn't set it to null in case eglInitialize() is called again later
        mDevice.reset(DisplayInitKey{});
        delete device;
    }

    mImplementation->terminate();

    mMemoryProgramCache.clear();
    mMemoryShaderCache.clear();
    mScratchBuffers.clear();
    mZeroFilledBuffers.clear();
    mBlobCache.setBlobCacheFuncs(nullptr, nullptr);

    mState.singleThreadPool.reset();
    mState.multiThreadPool.reset();

    mState.deviceLost = false;

    setUninitialized();

    {
        std::unique_lock<angle::SimpleMutex> lock(gl::GetDebugMutex());
        gl::UninitializeDebugAnnotations();
    }

    // TODO(jmadill): Store Platform in Display and deinit here.
    ANGLEResetDisplayPlatform(this);

    return NoError();
}

Error Display::releaseThread()
{
    if (mPendingInternalCleanup)
    {
        mPendingInternalCleanup = false;
        ANGLE_TRY(terminate(nullptr, TerminateReason::InternalCleanup));
    }
    // Need to check if initialized, because makeCurrent() may terminate the Display.
    if (!isInitialized())
    {
        return NoError();
    }
    ANGLE_TRY(mImplementation->releaseThread());
    return destroyInvalidEglObjects();
}

void Display::onUnlockMutex()
{
    mDisplayMutex.assertLocked();
    if (mPendingInternalCleanup)
    {
        mPendingInternalCleanup = false;
        (void)terminate(nullptr, TerminateReason::InternalCleanup);
    }
}

std::vector<const Config *> ThreadSafeDisplay::getConfigs(const egl::AttributeMap &attribs) const
{
    return mConfigSet->filter(attribs);
}

std::vector<const Config *> ThreadSafeDisplay::chooseConfig(const egl::AttributeMap &attribs) const
{
    egl::AttributeMap attribsWithDefaults = AttributeMap();

    // Insert default values for attributes that have either an Exact or Mask selection criteria,
    // and a default value that matters (e.g. isn't EGL_DONT_CARE):
    attribsWithDefaults.insert(EGL_COLOR_BUFFER_TYPE, EGL_RGB_BUFFER);
    attribsWithDefaults.insert(EGL_LEVEL, 0);
    attribsWithDefaults.insert(EGL_RENDERABLE_TYPE, EGL_OPENGL_ES_BIT);
    attribsWithDefaults.insert(EGL_SURFACE_TYPE, EGL_WINDOW_BIT);
    attribsWithDefaults.insert(EGL_TRANSPARENT_TYPE, EGL_NONE);
    if (getExtensions().pixelFormatFloat)
    {
        attribsWithDefaults.insert(EGL_COLOR_COMPONENT_TYPE_EXT,
                                   EGL_COLOR_COMPONENT_TYPE_FIXED_EXT);
    }

    // Add the caller-specified values (Note: the poorly-named insert() method will replace any
    // of the default values from above):
    for (const auto &attrib : attribs)
    {
        attribsWithDefaults.insert(attrib.first, attrib.second);
    }

    return mConfigSet->filter(attribsWithDefaults);
}

Error Display::createWindowSurface(const Config *configuration,
                                   EGLNativeWindowType window,
                                   const AttributeMap &attribs,
                                   Surface **outSurface)
{
    if (mThreadSafeImpl->testDeviceLost())
    {
        ANGLE_TRY(restoreLostDevice());
    }

    SurfaceID id;
    if (!mState.surfaceMap.allocateHandle(&id))
    {
        return Error(EGL_BAD_ALLOC, gl::err::kHandleExhaustion);
    }

    SurfacePointer surface(new WindowSurface(mImplementation, id, configuration, window, attribs,
                                             mFrontendFeatures->forceRobustResourceInit.enabled),
                           this);
    ANGLE_TRY(surface->initialize(this));

    ASSERT(outSurface != nullptr);
    *outSurface = surface.release();
    mState.surfaceMap.insert((*outSurface)->id(), *outSurface);

    WindowSurfaceMap *windowSurfaces = GetWindowSurfaces();
    ASSERT(windowSurfaces && windowSurfaces->find(window) == windowSurfaces->end());
    windowSurfaces->insert(std::make_pair(window, *outSurface));

    mSurface = *outSurface;

    return NoError();
}

Error Display::createPbufferSurface(const Config *configuration,
                                    const AttributeMap &attribs,
                                    Surface **outSurface)
{
    ASSERT(isInitialized());

    if (mThreadSafeImpl->testDeviceLost())
    {
        ANGLE_TRY(restoreLostDevice());
    }

    SurfaceID id;
    if (!mState.surfaceMap.allocateHandle(&id))
    {
        return Error(EGL_BAD_ALLOC, gl::err::kHandleExhaustion);
    }

    SurfacePointer surface(new PbufferSurface(mImplementation, id, configuration, attribs,
                                              mFrontendFeatures->forceRobustResourceInit.enabled),
                           this);
    ANGLE_TRY(surface->initialize(this));

    ASSERT(outSurface != nullptr);
    *outSurface = surface.release();
    mState.surfaceMap.insert((*outSurface)->id(), *outSurface);

    return NoError();
}

Error Display::createPbufferFromClientBuffer(const Config *configuration,
                                             EGLenum buftype,
                                             EGLClientBuffer clientBuffer,
                                             const AttributeMap &attribs,
                                             Surface **outSurface)
{
    ASSERT(isInitialized());

    if (mThreadSafeImpl->testDeviceLost())
    {
        ANGLE_TRY(restoreLostDevice());
    }

    SurfaceID id;
    if (!mState.surfaceMap.allocateHandle(&id))
    {
        return Error(EGL_BAD_ALLOC, gl::err::kHandleExhaustion);
    }

    SurfacePointer surface(
        new PbufferSurface(mImplementation, id, configuration, buftype, clientBuffer, attribs,
                           mFrontendFeatures->forceRobustResourceInit.enabled),
        this);
    ANGLE_TRY(surface->initialize(this));

    ASSERT(outSurface != nullptr);
    *outSurface = surface.release();
    mState.surfaceMap.insert((*outSurface)->id(), *outSurface);

    return NoError();
}

Error Display::createPixmapSurface(const Config *configuration,
                                   NativePixmapType nativePixmap,
                                   const AttributeMap &attribs,
                                   Surface **outSurface)
{
    ASSERT(isInitialized());

    if (mThreadSafeImpl->testDeviceLost())
    {
        ANGLE_TRY(restoreLostDevice());
    }

    SurfaceID id;
    if (!mState.surfaceMap.allocateHandle(&id))
    {
        return Error(EGL_BAD_ALLOC, gl::err::kHandleExhaustion);
    }

    SurfacePointer surface(
        new PixmapSurface(mImplementation, id, configuration, nativePixmap, attribs,
                          mFrontendFeatures->forceRobustResourceInit.enabled),
        this);
    ANGLE_TRY(surface->initialize(this));

    ASSERT(outSurface != nullptr);
    *outSurface = surface.release();
    mState.surfaceMap.insert((*outSurface)->id(), *outSurface);

    return NoError();
}

Error ThreadSafeDisplay::createImage(const gl::Context *context,
                                     EGLenum target,
                                     EGLClientBuffer buffer,
                                     const AttributeMap &attribs,
                                     egl::ImageID *outImageID)
{
    ASSERT(isInitialized());

    if (mThreadSafeImpl->testDeviceLost())
    {
        ANGLE_TRY(restoreLostDevice());
    }

    ImageID id;
    if (!mState.imageMap.allocateHandle(&id))
    {
        return Error(EGL_BAD_ALLOC, gl::err::kHandleExhaustion);
    }

    Display *display = static_cast<Display *>(this);

    egl::ImageSibling *sibling = nullptr;
    if (IsTextureTarget(target))
    {
        gl::Texture *texture =
            context->getTexture({egl_gl::EGLClientBufferToGLObjectHandle(buffer)});
        texture->onBindAsEglImageSource();
        sibling = texture;
    }
    else if (IsRenderbufferTarget(target))
    {
        sibling = context->getRenderbuffer({egl_gl::EGLClientBufferToGLObjectHandle(buffer)});
    }
    else if (IsExternalImageTarget(target))
    {
        sibling =
            new ExternalImageSibling(display->mImplementation, context, target, buffer, attribs);
    }
    else
    {
        UNREACHABLE();
    }
    ASSERT(sibling != nullptr);

    angle::UniqueObjectPointer<Image, Display> imagePtr(
        new Image(display->mImplementation, id, context, target, sibling, attribs), display);
    ANGLE_TRY(imagePtr->initialize(display, context));

    // Add this image to the imageMap and transfer the reference to it.
    ASSERT(outImageID != nullptr);
    *outImageID = id;
    mState.imageMap.insert(id, imagePtr.release());

    return NoError();
}

Error Display::createContext(const Config *configuration,
                             gl::Context *shareContext,
                             const AttributeMap &attribs,
                             gl::Context **outContext)
{
    ASSERT(!mTerminatedByApi);
    ASSERT(isInitialized());

    if (mThreadSafeImpl->testDeviceLost())
    {
        ANGLE_TRY(restoreLostDevice());
    }

    // This display texture sharing will allow the first context to create the texture share group.
    bool usingDisplayTextureShareGroup =
        attribs.get(EGL_DISPLAY_TEXTURE_SHARE_GROUP_ANGLE, EGL_FALSE) == EGL_TRUE;
    // This display semaphore sharing will allow the first context to create the semaphore share
    // group.
    bool usingDisplaySemaphoreShareGroup =
        attribs.get(EGL_DISPLAY_SEMAPHORE_SHARE_GROUP_ANGLE, EGL_FALSE) == EGL_TRUE;

    // mManagersMutex must taken before modifying mTextureManager.
    ScopedContextMutexLock mutexLock;
    ContextMutex *sharedContextMutex = nullptr;
    if (kIsContextMutexEnabled)
    {
        ASSERT(mManagersMutex != nullptr);
        if (shareContext != nullptr)
        {
            sharedContextMutex = shareContext->getContextMutex().getRoot();
        }
        else if (usingDisplayTextureShareGroup || usingDisplaySemaphoreShareGroup)
        {
            mutexLock          = ScopedContextMutexLock(mManagersMutex);
            sharedContextMutex = mManagersMutex->getRoot();
        }
        // When using shareTextures/Semaphores all Contexts in the Group must use mManagersMutex.
        ASSERT((!usingDisplayTextureShareGroup && !usingDisplaySemaphoreShareGroup) ||
               sharedContextMutex == mManagersMutex->getRoot());
        ASSERT(shareContext == nullptr ||
               (!usingDisplayTextureShareGroup && !usingDisplaySemaphoreShareGroup) ||
               shareContext->getContextMutex().getRoot() == mManagersMutex->getRoot());
    }

    gl::TextureManager *shareTextures = nullptr;
    if (usingDisplayTextureShareGroup)
    {
        ASSERT((mTextureManager == nullptr) == (mGlobalTextureShareGroupUsers == 0));
        if (mTextureManager == nullptr)
        {
            mTextureManager = new gl::TextureManager();
        }

        mGlobalTextureShareGroupUsers++;
        shareTextures = mTextureManager;
    }

    gl::SemaphoreManager *shareSemaphores = nullptr;
    if (usingDisplaySemaphoreShareGroup)
    {
        ASSERT((mSemaphoreManager == nullptr) == (mGlobalSemaphoreShareGroupUsers == 0));
        if (mSemaphoreManager == nullptr)
        {
            mSemaphoreManager = new gl::SemaphoreManager();
        }

        mGlobalSemaphoreShareGroupUsers++;
        shareSemaphores = mSemaphoreManager;
    }

    gl::MemoryProgramCache *programCachePointer = &mMemoryProgramCache;
    // Check context creation attributes to see if we are using EGL_ANGLE_program_cache_control.
    // If not, keep caching enabled for EGL_ANDROID_blob_cache, which can have its callbacks set
    // at any time.
    bool usesProgramCacheControl = attribs.contains(EGL_CONTEXT_PROGRAM_BINARY_CACHE_ENABLED_ANGLE);
    if (usesProgramCacheControl)
    {
        bool programCacheControlEnabled =
            (attribs.get(EGL_CONTEXT_PROGRAM_BINARY_CACHE_ENABLED_ANGLE, GL_FALSE) == GL_TRUE);
        // A program cache size of zero indicates it should be disabled.
        if (!programCacheControlEnabled || mMemoryProgramCache.maxSize() == 0)
        {
            programCachePointer = nullptr;
        }
    }

    gl::MemoryShaderCache *shaderCachePointer = &mMemoryShaderCache;
    // Check if shader caching frontend feature is enabled.
    if (!mFrontendFeatures->cacheCompiledShader.enabled)
    {
        shaderCachePointer = nullptr;
    }

    gl::Context *context =
        new gl::Context(this, configuration, shareContext, shareTextures, shareSemaphores,
                        sharedContextMutex, programCachePointer, shaderCachePointer, attribs,
                        mDisplayExtensions.get(), GetClientExtensions());
    Error error = context->initialize();
    if (error.isError())
    {
        delete context;
        return error;
    }

    if (shareContext != nullptr)
    {
        shareContext->setShared();
    }

    ASSERT(context != nullptr);
    mState.contextMap.insert(context->id(), context);

    ASSERT(outContext != nullptr);
    *outContext = context;
    return NoError();
}

Error ThreadSafeDisplay::makeCurrent(Thread *thread,
                                     gl::Context *previousContext,
                                     egl::Surface *drawSurface,
                                     egl::Surface *readSurface,
                                     gl::Context *context)
{
    ScopedContextMutexesLock contextLocks(previousContext, context);
    return makeCurrentLocked(thread, previousContext, drawSurface, readSurface, context);
}

Error ThreadSafeDisplay::makeCurrentLocked(Thread *thread,
                                           gl::Context *previousContext,
                                           egl::Surface *drawSurface,
                                           egl::Surface *readSurface,
                                           gl::Context *context)
{
    if (!isInitialized())
    {
        return NoError();
    }

    bool contextChanged = context != previousContext;
    if (previousContext != nullptr && contextChanged)
    {
        previousContext->getContextMutex().assertLocked();

        previousContext->setIsCurrentOnAnyThread(false);
        thread->setCurrent(nullptr);

        auto error = previousContext->unMakeCurrent();
        // Drop the reference that the thread held while the context was current.  If the context
        // is destroyed, and that was the last reference, free it, while its ContextMutex is still
        // locked (and kept alive by the caller).  The previous Context may have been created with
        // a different Display.
        ThreadSafeDisplay *previousDisplay = previousContext->getDisplay();
        if (previousDisplay->mState.contextMap.releaseRef(previousContext))
        {
            ANGLE_TRY(previousDisplay->destroyContextImpl(previousContext));
        }
        else if (previousDisplay->mTerminatedByApi.load(std::memory_order_acquire))
        {
            previousDisplay->mState.contextMap.invalidateContext(previousContext);
        }
        ANGLE_TRY(error);
    }

    {
        if (context != nullptr)
        {
            context->getContextMutex().assertLocked();
        }

        thread->setCurrent(context);
        ScopedResetThreadContextOnError resetOnError(thread, contextChanged);

        ANGLE_TRY(mThreadSafeImpl->makeCurrent(drawSurface, readSurface, context));

        if (context != nullptr)
        {
            ANGLE_TRY(context->makeCurrent(this, drawSurface, readSurface));
            if (contextChanged)
            {
                // eglMakeCurrent() validation fails if the context is current on another thread.
                ASSERT(!context->isCurrentOnAnyThread());
                context->setIsCurrentOnAnyThread(true);
                // The thread holds a reference to its current context.
                context->addRef();
            }
        }

        resetOnError.success();
    }

    // Tick all the scratch buffers to make sure they get cleaned up eventually if they stop being
    // used.
    mScratchBuffers.tick();
    mZeroFilledBuffers.tick();

    // If eglTerminate() has previously been called and Context was changed, schedule
    // InternalCleanup to invalidate any non-current Contexts, and possibly fully terminate the
    // Display and release all of its resources once the entry point's surface locks are released.
    // The caller runs it: eglMakeCurrent() in an unlocked tail call, and the entry points that lock
    // the display before unlocking it (Display::releaseThread() or Display::onUnlockMutex()).
    if (mTerminatedByApi.load(std::memory_order_acquire) && contextChanged)
    {
        mPendingInternalCleanup.store(true, std::memory_order_release);
    }

    return NoError();
}

Error ThreadSafeDisplay::destroyContextImpl(gl::Context *context)
{
    ASSERT(context->getRefCount() == 0 && context->isDestroyed());
    // Use scoped_ptr to make sure the context is always freed.
    std::unique_ptr<gl::Context> uniqueContextPtr(context);

    Error beforeDestroyError = mThreadSafeImpl->beforeDestroyContext(context);
    static_cast<Display *>(this)->releaseDisplayShareGroupResources(*uniqueContextPtr);
    Error destroyError = uniqueContextPtr->onDestroy(this);
    uniqueContextPtr.reset();
    ANGLE_TRY(mThreadSafeImpl->afterDestroyContext());
    ANGLE_TRY(beforeDestroyError);
    return destroyError;
}

void Display::releaseDisplayShareGroupResources(const gl::Context &context)
{
    if (!context.usingDisplayTextureShareGroup() && !context.usingDisplaySemaphoreShareGroup())
    {
        return;
    }

    if (mManagersMutex != nullptr)
    {
        // Display share group resources are protected by mManagersMutex.
        mManagersMutex->assertLocked();
    }

    if (context.usingDisplayTextureShareGroup())
    {
        ASSERT(mGlobalTextureShareGroupUsers >= 1 && mTextureManager != nullptr);
        if (mGlobalTextureShareGroupUsers == 1)
        {
            // If this is the last context using the global share group, destroy the global
            // texture manager so that the textures can be destroyed while a context still
            // exists
            mTextureManager->release(&context);
            mTextureManager = nullptr;
        }
        mGlobalTextureShareGroupUsers--;
    }

    if (context.usingDisplaySemaphoreShareGroup())
    {
        ASSERT(mGlobalSemaphoreShareGroupUsers >= 1 && mSemaphoreManager != nullptr);
        if (mGlobalSemaphoreShareGroupUsers == 1)
        {
            // If this is the last context using the global share group, destroy the global
            // semaphore manager so that the semaphores can be destroyed while a context still
            // exists
            mSemaphoreManager->release(&context);
            mSemaphoreManager = nullptr;
        }
        mGlobalSemaphoreShareGroupUsers--;
    }
}

Error Display::destroyContext(gl::Context *context)
{
    if (context == nullptr)
    {
        // The context handle is invalid, which validation catches, unless it is disabled.  The
        // entry point references a valid context, so another thread cannot free it.
        return Error(EGL_BAD_CONTEXT, "Invalid context");
    }

    // If the context is still current on at least 1 thread, or another thread uses it, just return
    // since it'll be destroyed once no threads reference it anymore.
    mState.contextMap.markDestroyed(context);
    return releaseContextRef(context);
}

bool Display::testDeviceLost()
{
    ASSERT(isInitialized());

    if (!mState.deviceLost && mThreadSafeImpl->testDeviceLost())
    {
        notifyDeviceLost();
    }

    return mState.deviceLost;
}

void Display::notifyDeviceLost()
{
    mState.notifyDeviceLost();
}

void Display::setBlobCacheFuncs(EGLSetBlobFuncANDROID set, EGLGetBlobFuncANDROID get)
{
    mBlobCache.setBlobCacheFuncs(set, get);
    mImplementation->setBlobCacheFuncs(set, get);
}

// static
EGLClientBuffer Display::GetNativeClientBuffer(const AHardwareBuffer *buffer)
{
    return angle::android::AHardwareBufferToClientBuffer(buffer);
}

// static
Error Display::CreateNativeClientBuffer(const egl::AttributeMap &attribMap,
                                        EGLClientBuffer *eglClientBuffer)
{
    int androidHardwareBufferFormat = gl::GetAndroidHardwareBufferFormatFromChannelSizes(attribMap);
    int width                       = attribMap.getAsInt(EGL_WIDTH, 0);
    int height                      = attribMap.getAsInt(EGL_HEIGHT, 0);
    int usage                       = attribMap.getAsInt(EGL_NATIVE_BUFFER_USAGE_ANDROID, 0);

    // https://developer.android.com/ndk/reference/group/a-hardware-buffer#ahardwarebuffer_lock
    // for AHardwareBuffer_lock()
    // The passed AHardwareBuffer must have one layer, otherwise the call will fail.
    constexpr int kLayerCount = 1;

    *eglClientBuffer = angle::android::CreateEGLClientBufferFromAHardwareBuffer(
        width, height, kLayerCount, androidHardwareBufferFormat, usage);

    return (*eglClientBuffer == nullptr)
               ? egl::Error(EGL_BAD_PARAMETER, "native client buffer allocation failed.")
               : NoError();
}

Error Display::waitClient(const gl::Context *context)
{
    return mImplementation->waitClient(context);
}

Error Display::waitNative(const gl::Context *context, EGLint engine)
{
    return mImplementation->waitNative(context, engine);
}

bool ThreadSafeDisplay::isValidConfig(const Config *config) const
{
    return mConfigSet->contains(config);
}

bool Display::hasExistingWindowSurface(EGLNativeWindowType window)
{
    WindowSurfaceMap *windowSurfaces = GetWindowSurfaces();
    ASSERT(windowSurfaces);

    return windowSurfaces->find(window) != windowSurfaces->end();
}

static ClientExtensions GenerateClientExtensions()
{
    ClientExtensions extensions;

    extensions.clientExtensions = true;
    extensions.platformBase     = true;
    extensions.platformANGLE    = true;

#if defined(ANGLE_ENABLE_D3D11)
    extensions.platformANGLED3D = true;
    extensions.platformDevice   = true;
#endif

#if defined(ANGLE_USE_GBM) || defined(ANGLE_USE_WAYLAND)
    extensions.platformGbmKHR = true;
#endif

#if defined(ANGLE_USE_WAYLAND)
    extensions.platformWaylandEXT = true;
#endif

#if defined(ANGLE_PLATFORM_LINUX) && (defined(ANGLE_ENABLE_OPENGL) || defined(ANGLE_ENABLE_VULKAN))
    extensions.platformSurfacelessMESA = true;
#endif

#if defined(ANGLE_ENABLE_D3D11)
    extensions.platformANGLED3D11ON12 = angle::IsWindows10OrLater();
    extensions.platformANGLED3DLUID   = true;
    extensions.platformANGLEDeviceId  = true;
#endif

#if defined(ANGLE_ENABLE_OPENGL)
    extensions.platformANGLEOpenGL = true;
#endif

#if defined(ANGLE_ENABLE_NULL)
    extensions.platformANGLENULL = true;
#endif

#if defined(ANGLE_ENABLE_WGPU)
    extensions.platformANGLEWebgpu = true;
#endif

#if defined(ANGLE_ENABLE_D3D11)
    extensions.deviceCreation          = true;
    extensions.deviceCreationD3D11     = true;
    extensions.experimentalPresentPath = true;
#endif

#if defined(ANGLE_ENABLE_VULKAN)
    extensions.platformANGLEVulkan           = true;
    extensions.platformANGLEVulkanDeviceUUID = true;
    extensions.platformANGLEDeviceId         = true;
#endif

#if defined(ANGLE_ENABLE_SWIFTSHADER)
    extensions.platformANGLEDeviceTypeSwiftShader = true;
#endif

#if defined(ANGLE_ENABLE_METAL)
    extensions.platformANGLEMetal    = true;
    extensions.platformANGLEDeviceId = true;
#endif

#if defined(ANGLE_USE_X11)
    extensions.x11Visual = true;
#endif

#if defined(ANGLE_PLATFORM_LINUX)
    extensions.platformANGLEDeviceTypeEGLANGLE = true;
#endif

#if defined(ANGLE_ENABLE_METAL)
    extensions.displayPowerPreferenceANGLE = true;
#endif

    extensions.clientGetAllProcAddresses = true;
    extensions.debug                     = true;
    extensions.featureControlANGLE       = true;
    extensions.deviceQueryEXT            = true;
    extensions.noErrorANGLE              = true;
    extensions.platformANGLEDisplayKey   = true;

    return extensions;
}

// static
const ClientExtensions &Display::GetClientExtensions()
{
    static const ClientExtensions clientExtensions = GenerateClientExtensions();
    return clientExtensions;
}

// static
const std::string &Display::GetClientExtensionString()
{
    static const angle::base::NoDestructor<std::string> clientExtensionsString(
        GenerateExtensionsString(GetClientExtensions()));
    return *clientExtensionsString;
}

DisplayExtensions Display::generateDisplayExtensions() const
{
    DisplayExtensions extensions = mImplementation->getExtensions();

    // Some extensions are always available because they are implemented in the EGL layer.
    extensions.createContext                   = true;
    extensions.createContextNoError            = !mFrontendFeatures->forceGlErrorChecking.enabled;
    extensions.createContextWebGLCompatibility = true;
    extensions.createContextBindGeneratesResource = true;
    extensions.createContextClientArrays          = true;
    extensions.pixelFormatFloat                   = true;
    extensions.reusableSyncKHR                    = true;

    // Force EGL_KHR_get_all_proc_addresses on.
    extensions.getAllProcAddresses = true;

    // Enable program cache control since it is not back-end dependent.
    extensions.programCacheControlANGLE = true;

    // Request extension is implemented in the ANGLE frontend
    extensions.createContextExtensionsEnabled = true;

    // Blob cache extension is provided by the ANGLE frontend
    extensions.blobCache = true;

    // The EGL_ANDROID_recordable extension is provided by the ANGLE frontend, and will always
    // say that ANativeWindow is not recordable.
    extensions.recordable = true;

    // EGL_ANGLE_create_context_backwards_compatible
    extensions.createContextBackwardsCompatible =
        mFrontendFeatures->enableCreateContextBackwardsCompatible.enabled;

    // EGL_ANGLE_memory_usage_report is implemented on front end.
    extensions.memoryUsageReportANGLE = true;

    // EGL_ANGLE_query_renderer_strings is implemented on front end.
    extensions.queryRendererStringsANGLE = true;

    return extensions;
}

bool Display::isValidNativeWindow(EGLNativeWindowType window) const
{
    return mImplementation->isValidNativeWindow(window);
}

EGLNativeWindowType Display::getNativeWindowForCreatePlatformWindowSurface(
    const void *nativeWindow) const
{
    // In X11, eglCreatePlatformWindowSurface and its EXT variant are passed a pointer to an X11
    // Window, while EGLNativeWindowType for X11 is the Window (XID) itself.
    // https://www.khronos.org/registry/EGL/extensions/KHR/EGL_KHR_platform_x11.txt
    const void *actualNativeWindow =
        mImplementation->getWindowSystem() == angle::NativeWindowSystem::X11
            ? *reinterpret_cast<const void *const *>(nativeWindow)
            : nativeWindow;

    return reinterpret_cast<EGLNativeWindowType>(const_cast<void *>(actualNativeWindow));
}

Error Display::validateClientBuffer(const Config *configuration,
                                    EGLenum buftype,
                                    EGLClientBuffer clientBuffer,
                                    const AttributeMap &attribs) const
{
    return mImplementation->validateClientBuffer(configuration, buftype, clientBuffer, attribs);
}

Error Display::validatePixmap(const Config *config,
                              EGLNativePixmapType pixmap,
                              const AttributeMap &attributes) const
{
    return mImplementation->validatePixmap(config, pixmap, attributes);
}

bool Display::isValidDisplay(const egl::Display *display)
{
    if (GetANGLEPlatformDisplayMap()->contains(display))
    {
        return true;
    }

    if (GetDevicePlatformDisplayMap()->contains(display))
    {
        return true;
    }

    return false;
}

bool Display::isValidNativeDisplay(EGLNativeDisplayType display)
{
    // TODO(jmadill): handle this properly
    if (display == EGL_DEFAULT_DISPLAY)
    {
        return true;
    }

#if defined(ANGLE_PLATFORM_WINDOWS) && !defined(ANGLE_ENABLE_WINDOWS_UWP)
    if (display == EGL_SOFTWARE_DISPLAY_ANGLE || display == EGL_D3D11_ONLY_DISPLAY_ANGLE)
    {
        return true;
    }
    return (WindowFromDC(display) != nullptr);
#else
    return true;
#endif
}

std::string Display::generateVendorString() const
{
    std::string vendorString     = "Google Inc.";
    std::string vendorStringImpl = mImplementation->getVendorString();
    if (!vendorStringImpl.empty())
    {
        vendorString += " (" + vendorStringImpl + ")";
    }
    return vendorString;
}

std::string Display::generateRendererString(bool includeFullVersion) const
{
    constexpr char kRendererString[]        = "ANGLE_GL_RENDERER";
    constexpr char kAndroidRendererString[] = "debug.angle.gl_renderer";

    std::string overrideRenderer =
        angle::GetEnvironmentVarOrAndroidProperty(kRendererString, kAndroidRendererString);
    if (!overrideRenderer.empty())
    {
        return overrideRenderer;
    }

    std::string vendorString(getBackendVendorString());
    std::string rendererString(getBackendRendererDescription());
    std::string versionString(getBackendVersionString(includeFullVersion));
    // Commas are used as a separator in ANGLE's renderer string, so remove commas from each
    // element.
    vendorString.erase(std::remove(vendorString.begin(), vendorString.end(), ','),
                       vendorString.end());
    rendererString.erase(std::remove(rendererString.begin(), rendererString.end(), ','),
                         rendererString.end());
    versionString.erase(std::remove(versionString.begin(), versionString.end(), ','),
                        versionString.end());

    std::ostringstream frontendRendererString;
    frontendRendererString << "ANGLE (" << vendorString << ", " << rendererString << ", "
                           << versionString << ")";
    return frontendRendererString.str();
}

void Display::initializeFrontendFeatures(angle::FrontendFeatures *frontendFeatures) const
{
    // Enable on all Impls
    ANGLE_FEATURE_CONDITION(frontendFeatures, loseContextOnOutOfMemory, true);
    ANGLE_FEATURE_CONDITION(frontendFeatures, loseHardenedContextOnBackendError, true);
    ANGLE_FEATURE_CONDITION(frontendFeatures, allowCompressedFormats, true);

    // If this feature is enabled, the context can be created with a certain requested version
    // via EGL_ANGLE_create_context_backwards_compatible. Otherwise, the context will be created
    // with the latest compatible version with the device.
    ANGLE_FEATURE_CONDITION(frontendFeatures, enableCreateContextBackwardsCompatible, true);

    // Togglable until work on the extension is complete - anglebug.com/40096838.
    ANGLE_FEATURE_CONDITION(frontendFeatures, emulatePixelLocalStorage, true);

    ANGLE_FEATURE_CONDITION(frontendFeatures, forceMinimumMaxVertexAttributes, false);

    // Incompatible redefinition of mutable textures is very tricky.  Changing the texture's base
    // level at the same time makes it much more tricky and is severely untested in dEQP.  There are
    // numerous GLES driver bugs around this combination of features.  Some backends of ANGLE are
    // also prone to bugs in this area.  This feature can be used to disallow this combination on
    // hardened contexts.
    ANGLE_FEATURE_CONDITION(frontendFeatures,
                            disallowNonZeroBaseLevelAndIncompatibleLevelsOnHardenedContexts, false);

    // When the IR is built, use it by default.
#ifdef ANGLE_IR
    ANGLE_FEATURE_CONDITION(frontendFeatures, useIr, true);
#endif

    mImplementation->initializeFrontendFeatures(frontendFeatures);
}

std::string Display::getBackendRendererDescription() const
{
    return mImplementation->getRendererDescription();
}

std::string Display::getBackendVendorString() const
{
    return mImplementation->getVendorString();
}

std::string Display::getBackendVersionString(bool includeFullVersion) const
{
    return mImplementation->getVersionString(includeFullVersion);
}

Surface *Display::getWGLSurface() const
{
    return mSurface;
}

gl::Version Display::getMaxSupportedESVersion() const
{
    return mImplementation->getMaxSupportedESVersion();
}

EGLint ThreadSafeDisplay::programCacheGetAttrib(EGLenum attrib) const
{
    switch (attrib)
    {
        case EGL_PROGRAM_CACHE_KEY_LENGTH_ANGLE:
            return static_cast<EGLint>(angle::kProgramCacheControlKeySize);

        case EGL_PROGRAM_CACHE_SIZE_ANGLE:
            return static_cast<EGLint>(mMemoryProgramCache.entryCount());

        default:
            UNREACHABLE();
            return 0;
    }
}

Error ThreadSafeDisplay::programCacheQuery(EGLint index,
                                           std::optional<angle::Span<uint8_t>> keyOut,
                                           EGLint *keysize,
                                           std::optional<angle::Span<uint8_t>> binaryOut,
                                           EGLint *binarysize) const
{
    ASSERT(index >= 0);
    ASSERT(keysize && binarysize);

    // Note: we check the index and size atomically under the blob cache mutex, since the cache
    // contents can change concurrently between validation and retrieval.
    BlobCache::Key programHash;
    size_t programBinarySize      = 0;
    BlobCache::GetAtResult result = mMemoryProgramCache.getAt(
        static_cast<size_t>(index), keyOut.has_value() ? &programHash : nullptr, binaryOut,
        &programBinarySize);
    switch (result)
    {
        case BlobCache::GetAtResult::NotFound:
            return egl::Error(EGL_BAD_ACCESS, "Program binary not accessible.");

        case BlobCache::GetAtResult::BufferTooSmall:
        {
            // Per EGL convention the out-parameters are left untouched on error; report the
            // required size in the message instead.
            std::ostringstream message;
            message << "Program binary too large or changed during access: " << programBinarySize
                    << " bytes required, " << binaryOut->size() << " provided.";
            return egl::Error(EGL_BAD_ACCESS, message.str());
        }

        case BlobCache::GetAtResult::Success:
            break;
    }

    if (keyOut.has_value())
    {
        ASSERT(keyOut->size() == angle::kProgramCacheControlKeySize);
        std::fill(keyOut->begin(), keyOut->end(), uint8_t{0});
        keyOut->copy_prefix_from(angle::Span(programHash));
    }

    *binarysize = static_cast<EGLint>(programBinarySize);
    *keysize    = static_cast<EGLint>(angle::kProgramCacheControlKeySize);

    return NoError();
}

Error ThreadSafeDisplay::programCachePopulate(angle::Span<const uint8_t> key,
                                              angle::Span<const uint8_t> binary)
{
    ASSERT(key.size() == angle::kProgramCacheControlKeySize);

    BlobCache::Key programHash;
    angle::Span(programHash).copy_from(key.first(BlobCache::kKeyLength));

    if (!mMemoryProgramCache.putBinary(programHash, binary))
    {
        return egl::Error(EGL_BAD_ACCESS, "Failed to copy program binary into the cache.");
    }

    return NoError();
}

EGLint ThreadSafeDisplay::programCacheResize(EGLint limit, EGLenum mode)
{
    switch (mode)
    {
        case EGL_PROGRAM_CACHE_RESIZE_ANGLE:
            return static_cast<EGLint>(mMemoryProgramCache.resize(static_cast<size_t>(limit)));

        case EGL_PROGRAM_CACHE_TRIM_ANGLE:
            return static_cast<EGLint>(mMemoryProgramCache.trim(static_cast<size_t>(limit)));

        default:
            UNREACHABLE();
            return 0;
    }
}

const char *ThreadSafeDisplay::queryStringi(const EGLint name, const EGLint index) const
{
    const char *result = nullptr;
    switch (name)
    {
        case EGL_FEATURE_NAME_ANGLE:
            result = mFeatures.get()[index]->name;
            break;
        case EGL_FEATURE_CATEGORY_ANGLE:
            result = angle::FeatureCategoryToString(mFeatures.get()[index]->category);
            break;
        case EGL_FEATURE_STATUS_ANGLE:
            result = angle::FeatureStatusToString(mFeatures.get()[index]->enabled);
            break;
        default:
            UNREACHABLE();
            return nullptr;
    }
    return result;
}

EGLAttrib ThreadSafeDisplay::queryAttrib(const EGLint attribute) const
{
    EGLAttrib value = 0;
    switch (attribute)
    {
        case EGL_DEVICE_EXT:
            value = reinterpret_cast<EGLAttrib>(mDevice.get());
            break;

        case EGL_FEATURE_COUNT_ANGLE:
            value = getFeatureCount();
            break;

        default:
            UNREACHABLE();
    }
    return value;
}

Error ThreadSafeDisplay::handleGPUSwitch()
{
    return mThreadSafeImpl->handleGPUSwitch(this);
}

Error ThreadSafeDisplay::forceGPUSwitch(EGLint gpuIDHigh, EGLint gpuIDLow)
{
    return mThreadSafeImpl->forceGPUSwitch(this, gpuIDHigh, gpuIDLow);
}

Error ThreadSafeDisplay::waitUntilWorkScheduled()
{
    ANGLE_TRY(mThreadSafeImpl->waitUntilWorkScheduled(this));
    return NoError();
}

Error Display::loseDevice()
{
    ASSERT(isInitialized());
    // The backend loses its device as a GPU failure would. The contexts and EGL see the loss as
    // they see a real one, so nothing is marked lost here.
    return mImplementation->loseDevice();
}

void Display::lockVulkanQueue()
{
    return mImplementation->lockVulkanQueue();
}

void Display::unlockVulkanQueue()
{
    return mImplementation->unlockVulkanQueue();
}

bool ThreadSafeDisplay::supportsDmaBufFormat(EGLint format) const
{
    return mThreadSafeImpl->supportsDmaBufFormat(format);
}

Error ThreadSafeDisplay::queryDmaBufFormats(angle::Span<EGLint> formats, EGLint *num_formats) const
{
    ANGLE_TRY(mThreadSafeImpl->queryDmaBufFormats(formats, num_formats));
    return NoError();
}

Error ThreadSafeDisplay::queryDmaBufModifiers(EGLint format,
                                              EGLint max_modifiers,
                                              EGLuint64KHR *modifiers,
                                              EGLBoolean *external_only,
                                              EGLint *num_modifiers) const
{
    ANGLE_TRY(mThreadSafeImpl->queryDmaBufModifiers(format, max_modifiers, modifiers, external_only,
                                                    num_modifiers));
    return NoError();
}

Error ThreadSafeDisplay::querySupportedCompressionRates(const Config *configuration,
                                                        const AttributeMap &attributes,
                                                        EGLint *rates,
                                                        EGLint rate_size,
                                                        EGLint *num_rates) const
{
    ANGLE_TRY(mThreadSafeImpl->querySupportedCompressionRates(configuration, attributes, rates,
                                                              rate_size, num_rates));

    return NoError();
}

angle::ImageLoadContext Display::getImageLoadContext() const
{
    angle::ImageLoadContext imageLoadContext;

    imageLoadContext.singleThreadPool = mState.singleThreadPool;
    imageLoadContext.multiThreadPool = mFrontendFeatures->singleThreadedTextureDecompression.enabled
                                           ? nullptr
                                           : mState.multiThreadPool;

    return imageLoadContext;
}

// static
void Display::InitTLS()
{
    TLSData *tlsData = new TLSData;

#if defined(ANGLE_PLATFORM_APPLE)
    SetDisplayTLS(tlsData);
#else
    gDisplayTLS = tlsData;
#endif
}

// static
angle::UnlockedTailCall *Display::GetCurrentThreadUnlockedTailCall()
{
    return &GetDisplayTLS()->unlockedTailCall;
}

// static
Error *Display::GetCurrentThreadErrorScratchSpace()
{
    return &GetDisplayTLS()->errorScratchSpace;
}

#if defined(ANGLE_ENABLE_ASSERTS)
void AssertCurrentThreadNotHoldingDisplayRefCount()
{
    TLSData *tls = GetDisplayTLS();
    ASSERT(tls != nullptr);
    ASSERT(tls->displayRefCount == 0);
}

void AssertCurrentThreadHoldingOneDisplayRefCount()
{
    TLSData *tls = GetDisplayTLS();
    ASSERT(tls != nullptr);
    ASSERT(tls->displayRefCount == 1);
}

void IncrementCurrentThreadDisplayRefCount()
{
    TLSData *tls = GetDisplayTLS();
    ASSERT(tls != nullptr);
    ++tls->displayRefCount;
}

void DecrementCurrentThreadDisplayRefCount()
{
    TLSData *tls = GetDisplayTLS();
    ASSERT(tls != nullptr);
    ASSERT(tls->displayRefCount == 1);
    --tls->displayRefCount;
}
#endif
}  // namespace egl
