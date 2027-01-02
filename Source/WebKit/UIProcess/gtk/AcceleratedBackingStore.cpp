/*
 * Copyright (C) 2016, 2023 Igalia S.L.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE COMPUTER, INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE COMPUTER, INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "AcceleratedBackingStore.h"

#include "AcceleratedBackingStoreMessages.h"
#include "AcceleratedSurfaceMessages.h"
#include "DRMMainDevice.h"
#include "Display.h"
#include "DrawingAreaMessages.h"
#include "DrawingAreaProxy.h"
#include "HardwareAccelerationManager.h"
#include "LayerTreeContext.h"
#include "MessageSenderInlines.h"
#include "RendererBufferTransportMode.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include <WebCore/DMABufBuffer.h>
#include <WebCore/FloatRect.h>
#include <WebCore/GLContext.h>
#include <WebCore/IntRect.h>
#include <WebCore/NativeImage.h>
#include <WebCore/PlatformDisplay.h>
#include <WebCore/ShareableBitmap.h>
#include <WebCore/SharedMemory.h>
#include <epoxy/egl.h>
#include <gtk/gtk.h>
#include <wtf/MainThread.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/glib/WTFGType.h>

#if USE(LIBDRM)
#include <drm_fourcc.h>
#endif

#if USE(GBM)
#include <WebCore/DRMDeviceManager.h>
#include <WebCore/GBMDevice.h>
#include <gbm.h>
#endif

#if PLATFORM(X11) && USE(GTK4)
#include <gdk/x11/gdkx.h>
#endif

WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_BEGIN
IGNORE_CLANG_WARNINGS_BEGIN("cast-align")
#include <skia/core/SkBitmap.h>
#include <skia/core/SkColorSpace.h>
#include <skia/core/SkPixmap.h>
IGNORE_CLANG_WARNINGS_END
WTF_IGNORE_WARNINGS_IN_THIRD_PARTY_CODE_END

namespace WebKit {
using namespace WebCore;

WTF_MAKE_TZONE_ALLOCATED_IMPL(AcceleratedBackingStore);

#if USE(GBM)
static bool canRenderIntoLinearBuffers(GLDisplay& glDisplay)
{
    // Drivers report as external only the modifiers of the buffers they can sample from, but not render into.
    for (const auto& format : glDisplay.bufferFormats()) {
        if (format.fourcc.value != DRM_FORMAT_XRGB8888 && format.fourcc.value != DRM_FORMAT_ARGB8888)
            continue;

        if (format.externalOnlyModifiers.contains(DRM_FORMAT_MOD_LINEAR))
            return false;
    }
    return true;
}
#endif

OptionSet<RendererBufferTransportMode> AcceleratedBackingStore::rendererBufferTransportMode()
{
    static OptionSet<RendererBufferTransportMode> mode;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        const char* disableDMABuf = getenv("WEBKIT_DISABLE_DMABUF_RENDERER");
        if (disableDMABuf && g_strcmp0(disableDMABuf, "0"))
            return;

        const char* platformExtensions = eglQueryString(nullptr, EGL_EXTENSIONS);
        if (!GLContext::isExtensionSupported(platformExtensions, "EGL_KHR_platform_gbm")
            && !GLContext::isExtensionSupported(platformExtensions, "EGL_MESA_platform_surfaceless")) {
            return;
        }

        mode.add(RendererBufferTransportMode::SharedMemory);

        const char* forceSHM = getenv("WEBKIT_DMABUF_RENDERER_FORCE_SHM");
        if (forceSHM && g_strcmp0(forceSHM, "0"))
            return;

#if USE(GBM)
        // Don't claim to support hardware buffers if we don't have a device to import them.
        const auto& device = drmMainDevice();
        if (device.isNull())
            return;
#endif

        if (auto* glDisplay = Display::singleton().glDisplay()) {
#if USE(GBM)
            // When the GL display is not shared with GTK the buffers are mapped to be painted, so they have to be linear.
            // Don't claim to support hardware buffers if the driver can't render into linear buffers, like NVIDIA.
            if (!Display::singleton().glDisplayIsSharedWithGtk() && !canRenderIntoLinearBuffers(*glDisplay))
                return;
#endif

            const auto& eglExtensions = glDisplay->extensions();
            if (eglExtensions.KHR_image_base && eglExtensions.EXT_image_dma_buf_import)
                mode.add(RendererBufferTransportMode::Hardware);
        }
    });
    return mode;
}

static bool gtkCanUseHardwareAcceleration()
{
    static bool canUseHardwareAcceleration;
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        GUniqueOutPtr<GError> error;
#if USE(GTK4)
        canUseHardwareAcceleration = gdk_display_prepare_gl(gdk_display_get_default(), &error.outPtr());
#else
        auto* window = gtk_window_new(GTK_WINDOW_POPUP);
        gtk_widget_realize(window);
        auto context = adoptGRef(gdk_window_create_gl_context(gtk_widget_get_window(window), &error.outPtr()));
        canUseHardwareAcceleration = !!context;
        gtk_widget_destroy(window);
#endif
        if (!canUseHardwareAcceleration)
            g_warning("Disabled hardware acceleration because GTK failed to initialize GL: %s.", error->message);
    });
    return canUseHardwareAcceleration;
}

bool AcceleratedBackingStore::canUseHardwareAcceleration()
{
    if (!rendererBufferTransportMode().isEmpty())
        return gtkCanUseHardwareAcceleration();
    return false;
}

#if USE(GBM)
Vector<RendererBufferFormat> AcceleratedBackingStore::preferredBufferFormats()
{
    auto mode = rendererBufferTransportMode();
    if (!mode.contains(RendererBufferTransportMode::Hardware))
        return { };

    auto& display = Display::singleton();
    const char* formatString = getenv("WEBKIT_DMABUF_RENDERER_BUFFER_FORMAT");
    if (formatString && *formatString) {
        auto tokens = String::fromUTF8(formatString).split(':');
        if (!tokens.isEmpty() && tokens[0].length() >= 2 && tokens[0].length() <= 4) {
            RendererBufferFormat format;
            format.usage = display.glDisplayIsSharedWithGtk() ? RendererBufferFormat::Usage::Rendering : RendererBufferFormat::Usage::Mapping;
            format.drmDevice = drmMainDevice();
            uint32_t fourcc = fourcc_code(tokens[0][0], tokens[0][1], tokens[0].length() > 2 ? tokens[0][2] : ' ', tokens[0].length() > 3 ? tokens[0][3] : ' ');
            char* endptr = nullptr;
            uint64_t modifier = tokens.size() > 1 ? g_ascii_strtoull(makeUTF8CString(tokens[1]).legacyCStringPointer(), &endptr, 16) : DRM_FORMAT_MOD_INVALID;
            if (!(modifier == G_MAXUINT64 && errno == ERANGE) && !(!modifier && !endptr)) {
                format.formats.append({ fourcc, { modifier } });
                return { WTF::move(format) };
            }
        }

        WTFLogAlways("Invalid format %s set in WEBKIT_DMABUF_RENDERER_BUFFER_FORMAT, ignoring...", formatString);
    }

    if (!display.glDisplayIsSharedWithGtk()) {
        RendererBufferFormat format;
        format.usage = RendererBufferFormat::Usage::Mapping;
        format.drmDevice = drmMainDevice();
        format.formats.append({ DRM_FORMAT_XRGB8888, { DRM_FORMAT_MOD_LINEAR } });
        format.formats.append({ DRM_FORMAT_ARGB8888, { DRM_FORMAT_MOD_LINEAR } });
        return { WTF::move(format) };
    }

    RELEASE_ASSERT(display.glDisplay());

    const auto& glDisplayFormats = display.glDisplay()->bufferFormats();
    Vector<RendererBufferFormat::Format> formats;
#if GTK_CHECK_VERSION(4, 13, 4)
    auto* gdkFormats = gdk_display_get_dmabuf_formats(display.gdkDisplay());
    for (const auto& format : glDisplayFormats) {
        Vector<uint64_t, 1> modifiers;
        for (auto modifier : format.modifiers) {
            if (gdk_dmabuf_formats_contains(gdkFormats, format.fourcc.value, modifier))
                modifiers.append(modifier);
        }
        if (!modifiers.isEmpty())
            formats.append({ format.fourcc.value, WTF::move(modifiers) });
    }
#else
    formats = glDisplayFormats.map([](const auto& format) -> RendererBufferFormat::Format {
        return { format.fourcc.value, format.modifiers };
    });
#endif

    RendererBufferFormat format;
    format.usage = RendererBufferFormat::Usage::Rendering;
    format.drmDevice = drmMainDevice();
    format.formats = WTF::move(formats);
    return { WTF::move(format) };
}
#endif

Ref<AcceleratedBackingStore> AcceleratedBackingStore::create(WebPageProxy& webPage)
{
    return adoptRef(*new AcceleratedBackingStore(webPage));
}

AcceleratedBackingStore::AcceleratedBackingStore(WebPageProxy& webPage)
    : m_webPage(webPage)
    , m_fenceMonitor([this] {
        if (m_webPage)
            queuePendingDamageDraw();
    })
    , m_legacyMainFrameProcess(webPage.legacyMainFrameProcess())
{
}

void AcceleratedBackingStore::queuePendingDamageDraw()
{
    auto* viewWidget = m_webPage->viewWidget();

#if !USE(GTK4)
    // GTK4 hands the damage to the texture builder, but on GTK3 the widget has to be
    // invalidated per rect, otherwise every frame repaints and uploads the whole view.
    if (!m_pendingDamageRects.isEmpty() && m_committedBuffer) {
        auto deviceScaleFactor = m_webPage->deviceScaleFactor();
        for (const auto& rect : m_pendingDamageRects) {
            FloatRect scaledRect(rect);
            scaledRect.scale(1 / deviceScaleFactor);
            auto widgetRect = enclosingIntRect(scaledRect);
            gtk_widget_queue_draw_area(viewWidget, widgetRect.x(), widgetRect.y(), widgetRect.width(), widgetRect.height());
        }
        return;
    }
#endif

    gtk_widget_queue_draw(viewWidget);
}

AcceleratedBackingStore::~AcceleratedBackingStore()
{
    // Buffers hold their texture and the texture holds the buffer until GTK disposes it; releasing breaks the cycle.
    if (auto buffer = std::exchange(m_committedBuffer, nullptr))
        buffer->release();
#if USE(GTK4) && ASSERT_ENABLED
    for (auto& buffer : m_buffers.values())
        ASSERT(!buffer->texture());
#endif

    if (m_surfaceID) {
        if (RefPtr legacyMainFrameProcess = m_legacyMainFrameProcess.get())
            legacyMainFrameProcess->removeMessageReceiver(Messages::AcceleratedBackingStore::messageReceiverName(), m_surfaceID);
    }

    if (m_gdkGLContext && m_gdkGLContext.get() == gdk_gl_context_get_current())
        gdk_gl_context_clear_current();
}

AcceleratedBackingStore::Buffer::Buffer(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, const IntSize& size, RendererBufferFormat::Usage usage)
    : m_webPage(webPage)
    , m_legacyMainFrameProcess(webPage.legacyMainFrameProcess())
    , m_id(id)
    , m_surfaceID(surfaceID)
    , m_size(size)
    , m_usage(usage)
{
}

float AcceleratedBackingStore::Buffer::deviceScaleFactor() const
{
    return m_webPage ? m_webPage->deviceScaleFactor() : 1;
}

#if USE(GTK4)
void AcceleratedBackingStore::Buffer::snapshot(GtkSnapshot* gtkSnapshot) const
{
    if (!m_webPage)
        return;

    FloatSize unscaledSize = m_size;
    unscaledSize.scale(1. / m_webPage->deviceScaleFactor());
    graphene_rect_t bounds = GRAPHENE_RECT_INIT(0, 0, unscaledSize.width(), unscaledSize.height());

    if (auto* texture = this->texture()) {
        gtk_snapshot_append_texture(gtkSnapshot, texture, &bounds);
        return;
    }

    if (auto* surface = this->surface()) {
        RefPtr<cairo_t> cr = adoptRef(gtk_snapshot_append_cairo(gtkSnapshot, &bounds));
        cairo_set_source_surface(cr.get(), surface, 0, 0);
        cairo_set_operator(cr.get(), CAIRO_OPERATOR_OVER);
        cairo_paint(cr.get());
    }
}
#else
void AcceleratedBackingStore::Buffer::paint(cairo_t* cr, const IntRect& clipRect) const
{
    if (!m_webPage)
        return;

    if (auto textureID = this->textureID()) {
        cairo_save(cr);
        gdk_cairo_draw_from_gl(cr, gtk_widget_get_window(m_webPage->viewWidget()), textureID, GL_TEXTURE, m_webPage->deviceScaleFactor(), 0, 0, m_size.width(), m_size.height());
        cairo_restore(cr);
        return;
    }

    if (auto* surface = this->surface()) {
        cairo_save(cr);
        // Clip in widget coordinates, before the flip below, so that only clipRect is painted.
        cairo_rectangle(cr, clipRect.x(), clipRect.y(), clipRect.width(), clipRect.height());
        cairo_clip(cr);
#if USE(GBM)
        if (type() == Type::Gbm) {
            cairo_matrix_t transform;
            cairo_matrix_init(&transform, 1, 0, 0, -1, 0, static_cast<float>(m_size.height() / m_webPage->deviceScaleFactor()));
            cairo_transform(cr, &transform);
        }
#endif
        cairo_set_source_surface(cr, surface, 0, 0);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        cairo_paint(cr);
        cairo_restore(cr);
    }
}
#endif

void AcceleratedBackingStore::Buffer::didRelease() const
{
    if (!m_surfaceID)
        return;

    if (RefPtr legacyMainFrameProcess = m_legacyMainFrameProcess)
        legacyMainFrameProcess->send(Messages::AcceleratedSurface::ReleaseBuffer(m_id, { }), m_surfaceID);
}

void AcceleratedBackingStore::Buffer::discard() const
{
    if (!m_surfaceID)
        return;

    if (RefPtr legacyMainFrameProcess = m_legacyMainFrameProcess)
        legacyMainFrameProcess->send(Messages::AcceleratedSurface::DiscardBuffer(m_id), m_surfaceID);
}

#if USE(GTK4)
static RefPtr<NativeImage> nativeImageFromGdkTexture(GdkTexture* texture)
{
    if (!texture)
        return nullptr;

    auto imageInfo = SkImageInfo::MakeN32Premul(gdk_texture_get_width(texture), gdk_texture_get_height(texture), SkColorSpace::MakeSRGB());
    SkBitmap bitmap;
    if (!bitmap.tryAllocPixels(imageInfo))
        return nullptr;

    gdk_texture_download(texture, reinterpret_cast<guchar*>(bitmap.getPixels()), imageInfo.minRowBytes());
    bitmap.setImmutable();
    return NativeImage::create(bitmap.asImage());
}
#endif

#if GTK_CHECK_VERSION(4, 13, 4)
RefPtr<AcceleratedBackingStore::Buffer> AcceleratedBackingStore::BufferDMABuf::create(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, RendererBufferFormat::Usage usage, DMABufBufferAttributes&& dmaBufAttributes)
{
    GRefPtr<GdkDmabufTextureBuilder> builder = adoptGRef(gdk_dmabuf_texture_builder_new());
    gdk_dmabuf_texture_builder_set_display(builder.get(), gtk_widget_get_display(webPage.viewWidget()));
    gdk_dmabuf_texture_builder_set_width(builder.get(), dmaBufAttributes.size.width());
    gdk_dmabuf_texture_builder_set_height(builder.get(), dmaBufAttributes.size.height());
    gdk_dmabuf_texture_builder_set_fourcc(builder.get(), dmaBufAttributes.fourcc.value);
    gdk_dmabuf_texture_builder_set_modifier(builder.get(), dmaBufAttributes.modifier);
    auto planeCount = dmaBufAttributes.fds.size();
    gdk_dmabuf_texture_builder_set_n_planes(builder.get(), planeCount);
    for (unsigned i = 0; i < planeCount; ++i) {
        gdk_dmabuf_texture_builder_set_fd(builder.get(), i, dmaBufAttributes.fds[i].value());
        gdk_dmabuf_texture_builder_set_stride(builder.get(), i, dmaBufAttributes.strides[i]);
        gdk_dmabuf_texture_builder_set_offset(builder.get(), i, dmaBufAttributes.offsets[i]);
    }

    return adoptRef(*new BufferDMABuf(webPage, id, surfaceID, dmaBufAttributes.size, usage, WTF::move(dmaBufAttributes.fds), WTF::move(builder)));
}

AcceleratedBackingStore::BufferDMABuf::BufferDMABuf(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, const IntSize& size, RendererBufferFormat::Usage usage, Vector<UnixFileDescriptor>&& fds, GRefPtr<GdkDmabufTextureBuilder>&& builder)
    : Buffer(webPage, id, surfaceID, size, usage)
    , m_fds(WTF::move(fds))
    , m_builder(WTF::move(builder))
{
}

bool AcceleratedBackingStore::BufferDMABuf::didUpdateContents(Buffer* previousBuffer, Rects&& damageRects)
{
    if (!damageRects.isEmpty() && previousBuffer && previousBuffer->texture()) {
        gdk_dmabuf_texture_builder_set_update_texture(m_builder.get(), previousBuffer->texture());
        RefPtr<cairo_region_t> region = adoptRef(cairo_region_create());
        for (const auto& rect : damageRects) {
            cairo_rectangle_int_t cairoRect = rect;
            cairo_region_union_rectangle(region.get(), &cairoRect);
        }
        gdk_dmabuf_texture_builder_set_update_region(m_builder.get(), region.get());
    }

    ref();
    GUniqueOutPtr<GError> error;
    m_texture = adoptGRef(gdk_dmabuf_texture_builder_build(m_builder.get(), +[](gpointer userData) {
        ensureOnMainThread([userData] {
            Ref buffer = adoptRef(*static_cast<BufferDMABuf*>(userData));
            buffer->didRelease();
        });
    }, this, &error.outPtr()));

    gdk_dmabuf_texture_builder_set_update_texture(m_builder.get(), nullptr);
    gdk_dmabuf_texture_builder_set_update_region(m_builder.get(), nullptr);

    if (!m_texture) {
        WTFLogAlways("Failed to create DMA-BUF texture of size %dx%d: %s", m_size.width(), m_size.height(), error ? error->message : "unknown error"); // NOLINT

        // When gdk_dmabuf_texture_builder_build fails the destroy notify isn't called, so we need to manually deref.
        deref();

        return false;
    }

    return true;
}

RendererBufferDescription AcceleratedBackingStore::BufferDMABuf::description() const
{
    return { RendererBufferDescription::Type::DMABuf, m_usage, gdk_dmabuf_texture_builder_get_fourcc(m_builder.get()), gdk_dmabuf_texture_builder_get_modifier(m_builder.get()) };
}

RefPtr<NativeImage> AcceleratedBackingStore::BufferDMABuf::asNativeImageForTesting() const
{
    return nativeImageFromGdkTexture(m_texture.get());
}

void AcceleratedBackingStore::BufferDMABuf::release()
{
    // didRelease will be called by the texture destroy notify when GTK no longer needs it.
    m_texture = nullptr;
}
#endif

RefPtr<AcceleratedBackingStore::Buffer> AcceleratedBackingStore::BufferEGLImage::create(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, const IntSize& size, RendererBufferFormat::Usage usage, DMABufBufferAttributes&& dmaBufAttributes)
{
    auto* glDisplay = Display::singleton().glDisplay();
    if (!glDisplay)
        return nullptr;

    auto* image = DMABufBuffer::createEGLImage(*glDisplay, dmaBufAttributes);
    if (!image) {
        WTFLogAlways("Failed to create EGL image from DMABuf of size %dx%d", size.width(), size.height());
        return nullptr;
    }

    return adoptRef(*new BufferEGLImage(webPage, id, surfaceID, size, usage, WTF::move(dmaBufAttributes), image));
}

AcceleratedBackingStore::BufferEGLImage::BufferEGLImage(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, const IntSize& size, RendererBufferFormat::Usage usage, DMABufBufferAttributes&& dmaBufAttributes, EGLImage image)
    : Buffer(webPage, id, surfaceID, size, usage)
    , m_dmaBufAttributes(WTF::move(dmaBufAttributes))
    , m_image(image)
{
}

AcceleratedBackingStore::BufferEGLImage::~BufferEGLImage()
{
    if (auto* glDisplay = Display::singleton().glDisplay())
        glDisplay->destroyImage(m_image);

#if !USE(GTK4)
    if (m_textureID) {
        gdk_gl_context_make_current(m_gdkGLContext.get());
        glDeleteTextures(1, &m_textureID);
    }
#endif
}

#if USE(GTK4)
struct Texture {
    Texture()
        : context(gdk_gl_context_get_current())
    {
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }

    ~Texture()
    {
        gdk_gl_context_make_current(context.get());
        glDeleteTextures(1, &id);
    }

    GRefPtr<GdkGLContext> context;
    unsigned id { 0 };
};
WEBKIT_DEFINE_ASYNC_DATA_STRUCT(Texture)
#endif

bool AcceleratedBackingStore::BufferEGLImage::didUpdateContents(Buffer*, Rects&&)
{
#if USE(GTK4)
    auto* texture = createTexture();
    glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, m_image);

    m_texture = adoptGRef(gdk_gl_texture_new(texture->context.get(), texture->id, m_size.width(), m_size.height(), [](gpointer userData) {
        destroyTexture(static_cast<Texture*>(userData));
    }, texture));
#else
    if (!m_textureID) {
        m_gdkGLContext = gdk_gl_context_get_current();
        glGenTextures(1, &m_textureID);
        glBindTexture(GL_TEXTURE_2D, m_textureID);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, m_image);
    }
#endif
    return true;
}

RendererBufferDescription AcceleratedBackingStore::BufferEGLImage::description() const
{
    return { RendererBufferDescription::Type::DMABuf, m_usage, m_dmaBufAttributes.fourcc.value, m_dmaBufAttributes.modifier };
}

RefPtr<NativeImage> AcceleratedBackingStore::BufferEGLImage::asNativeImageForTesting() const
{
#if USE(GTK4)
    return nativeImageFromGdkTexture(m_texture.get());
#else
    return nullptr;
#endif
}

void AcceleratedBackingStore::BufferEGLImage::release()
{
#if USE(GTK4)
    m_texture = nullptr;
#endif
    didRelease();
}

#if USE(GBM)
RefPtr<AcceleratedBackingStore::Buffer> AcceleratedBackingStore::BufferGBM::create(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, const IntSize& size, RendererBufferFormat::Usage usage, uint32_t format, UnixFileDescriptor&& fd, uint32_t stride)
{
    auto& manager = DRMDeviceManager::singleton();
    if (!manager.isInitialized()) {
        DRMDevice device = drmMainDevice();
        manager.initializeMainDevice(WTF::move(device));
    }
    auto gbmDevice = manager.mainGBMDevice(DRMDeviceManager::NodeType::Render);
    if (!gbmDevice) {
        WTFLogAlways("Failed to get GBM device");
        return nullptr;
    }

    struct gbm_import_fd_data fdData = { fd.value(), static_cast<uint32_t>(size.width()), static_cast<uint32_t>(size.height()), stride, format };
    auto* buffer = gbm_bo_import(gbmDevice->device(), GBM_BO_IMPORT_FD, &fdData, GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR);
    if (!buffer) {
        WTFLogAlways("Failed to import DMABuf with file descriptor %d", fd.value());
        return nullptr;
    }

    return adoptRef(*new BufferGBM(webPage, id, surfaceID, size, usage, WTF::move(fd), buffer));
}

AcceleratedBackingStore::BufferGBM::BufferGBM(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, const IntSize& size, RendererBufferFormat::Usage usage, UnixFileDescriptor&& fd, struct gbm_bo* buffer)
    : Buffer(webPage, id, surfaceID, size, usage)
    , m_fd(WTF::move(fd))
    , m_buffer(buffer)
#if GTK_CHECK_VERSION(4, 16, 0)
    , m_builder(adoptGRef(gdk_memory_texture_builder_new()))
#endif
{
#if GTK_CHECK_VERSION(4, 16, 0)
    gdk_memory_texture_builder_set_width(m_builder.get(), m_size.width());
    gdk_memory_texture_builder_set_height(m_builder.get(), m_size.height());
    gdk_memory_texture_builder_set_format(m_builder.get(), gbm_bo_get_format(m_buffer) == DRM_FORMAT_ARGB8888 ? GDK_MEMORY_DEFAULT : GDK_MEMORY_B8G8R8X8);
#endif
}

AcceleratedBackingStore::BufferGBM::~BufferGBM()
{
    gbm_bo_destroy(m_buffer);
}

bool AcceleratedBackingStore::BufferGBM::didUpdateContents(Buffer* previousBuffer, Rects&& damageRects)
{
    uint32_t mapStride = 0;
    void* mapData = nullptr;
    void* map = gbm_bo_map(m_buffer, 0, 0, static_cast<uint32_t>(m_size.width()), static_cast<uint32_t>(m_size.height()), GBM_BO_TRANSFER_READ, &mapStride, &mapData);
    if (!map)
        return false;

    struct BufferData {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(BufferData);
        RefPtr<BufferGBM> buffer;
        void* data;
    };
    auto bufferData = makeUnique<BufferData>(BufferData { const_cast<BufferGBM*>(this), mapData });

#if GTK_CHECK_VERSION(4, 16, 0)
    gdk_memory_texture_builder_set_stride(m_builder.get(), mapStride);

    if (!damageRects.isEmpty() && previousBuffer && previousBuffer->texture()) {
        gdk_memory_texture_builder_set_update_texture(m_builder.get(), previousBuffer->texture());
        RefPtr<cairo_region_t> region = adoptRef(cairo_region_create());
        for (const auto& rect : damageRects) {
            cairo_rectangle_int_t cairoRect = rect;
            cairo_region_union_rectangle(region.get(), &cairoRect);
        }
        gdk_memory_texture_builder_set_update_region(m_builder.get(), region.get());
    }

    GRefPtr<GBytes> bytes = adoptGRef(g_bytes_new_with_free_func(map, mapStride * m_size.height(), [](void* userData) {
        std::unique_ptr<BufferData> bufferData(static_cast<BufferData*>(userData));
        gbm_bo_unmap(bufferData->buffer->m_buffer, bufferData->data);
    }, bufferData.release()));
    gdk_memory_texture_builder_set_bytes(m_builder.get(), bytes.get());

    m_texture = adoptGRef(gdk_memory_texture_builder_build(m_builder.get()));

    gdk_memory_texture_builder_set_update_texture(m_builder.get(), nullptr);
    gdk_memory_texture_builder_set_update_region(m_builder.get(), nullptr);
#else
    auto cairoFormat = gbm_bo_get_format(m_buffer) == DRM_FORMAT_ARGB8888 ? CAIRO_FORMAT_ARGB32 : CAIRO_FORMAT_RGB24;
    m_surface = adoptRef(cairo_image_surface_create_for_data(static_cast<unsigned char*>(map), cairoFormat, m_size.width(), m_size.height(), mapStride));
    cairo_surface_set_device_scale(m_surface.get(), deviceScaleFactor(), deviceScaleFactor());

    static cairo_user_data_key_t s_surfaceDataKey;
    cairo_surface_set_user_data(m_surface.get(), &s_surfaceDataKey, bufferData.release(), [](void* data) {
        std::unique_ptr<BufferData> bufferData(static_cast<BufferData*>(data));
        gbm_bo_unmap(bufferData->buffer->m_buffer, bufferData->data);
    });

    UNUSED_PARAM(previousBuffer);
    UNUSED_PARAM(damageRects);
#endif
    return true;
}

RendererBufferDescription AcceleratedBackingStore::BufferGBM::description() const
{
    return { RendererBufferDescription::Type::DMABuf, m_usage, gbm_bo_get_format(m_buffer), gbm_bo_get_modifier(m_buffer) };
}

RefPtr<NativeImage> AcceleratedBackingStore::BufferGBM::asNativeImageForTesting() const
{
#if GTK_CHECK_VERSION(4, 16, 0)
    return nativeImageFromGdkTexture(m_texture.get());
#else
    if (!m_surface)
        return nullptr;

    auto imageInfo = SkImageInfo::MakeN32Premul(cairo_image_surface_get_width(m_surface.get()), cairo_image_surface_get_height(m_surface.get()), SkColorSpace::MakeSRGB());
    SkBitmap bitmap;
    if (!bitmap.tryAllocPixels(imageInfo))
        return nullptr;

    SkPixmap pixmap(imageInfo, cairo_image_surface_get_data(m_surface.get()), cairo_image_surface_get_stride(m_surface.get()));
    if (!bitmap.writePixels(pixmap))
        return nullptr;

    bitmap.setImmutable();
    return NativeImage::create(bitmap.asImage());
#endif
}

void AcceleratedBackingStore::BufferGBM::release()
{
#if GTK_CHECK_VERSION(4, 16, 0)
    m_texture = nullptr;
#else
    m_surface = nullptr;
#endif
    didRelease();
}
#endif

RefPtr<AcceleratedBackingStore::Buffer> AcceleratedBackingStore::BufferSHM::create(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, RefPtr<ShareableBitmap>&& bitmap)
{
    if (!bitmap)
        return nullptr;

    return adoptRef(*new BufferSHM(webPage, id, surfaceID, WTF::move(bitmap)));
}

AcceleratedBackingStore::BufferSHM::BufferSHM(WebPageProxy& webPage, RendererBufferIdentifier id, uint64_t surfaceID, RefPtr<ShareableBitmap>&& bitmap)
    : Buffer(webPage, id, surfaceID, bitmap->size(), RendererBufferFormat::Usage::Rendering)
    , m_bitmap(WTF::move(bitmap))
#if GTK_CHECK_VERSION(4, 16, 0)
    , m_builder(adoptGRef(gdk_memory_texture_builder_new()))
#endif
{
#if GTK_CHECK_VERSION(4, 16, 0)
    gdk_memory_texture_builder_set_width(m_builder.get(), m_bitmap->size().width());
    gdk_memory_texture_builder_set_height(m_builder.get(), m_bitmap->size().height());
    gdk_memory_texture_builder_set_format(m_builder.get(), GDK_MEMORY_DEFAULT);
    gdk_memory_texture_builder_set_stride(m_builder.get(), m_bitmap->bytesPerRow());
#endif
}

bool AcceleratedBackingStore::BufferSHM::didUpdateContents(Buffer* previousBuffer, Rects&& damageRects)
{
#if GTK_CHECK_VERSION(4, 16, 0)
    if (!damageRects.isEmpty() && previousBuffer && previousBuffer->texture()) {
        gdk_memory_texture_builder_set_update_texture(m_builder.get(), previousBuffer->texture());
        RefPtr<cairo_region_t> region = adoptRef(cairo_region_create());
        for (const auto& rect : damageRects) {
            cairo_rectangle_int_t cairoRect = rect;
            cairo_region_union_rectangle(region.get(), &cairoRect);
        }
        gdk_memory_texture_builder_set_update_region(m_builder.get(), region.get());
    }

    m_bitmap->ref();
    GRefPtr<GBytes> bytes = adoptGRef(g_bytes_new_with_free_func(m_bitmap->mutableSpan().data(), m_bitmap->sizeInBytes(), [](void* userData) {
        static_cast<ShareableBitmap*>(userData)->deref();
    }, m_bitmap.get()));
    gdk_memory_texture_builder_set_bytes(m_builder.get(), bytes.get());

    m_texture = adoptGRef(gdk_memory_texture_builder_build(m_builder.get()));

    gdk_memory_texture_builder_set_update_texture(m_builder.get(), nullptr);
    gdk_memory_texture_builder_set_update_region(m_builder.get(), nullptr);
#else
    m_surface = adoptRef(cairo_image_surface_create_for_data(m_bitmap->mutableSpan().data(), CAIRO_FORMAT_ARGB32, m_size.width(), m_size.height(), m_bitmap->bytesPerRow()));
    m_bitmap->ref();
    static cairo_user_data_key_t s_surfaceDataKey;
    cairo_surface_set_user_data(m_surface.get(), &s_surfaceDataKey, m_bitmap.get(), [](void* userData) {
        static_cast<ShareableBitmap*>(userData)->deref();
    });
    cairo_surface_set_device_scale(m_surface.get(), deviceScaleFactor(), deviceScaleFactor());

    UNUSED_PARAM(previousBuffer);
    UNUSED_PARAM(damageRects);
#endif
    return true;
}

RendererBufferDescription AcceleratedBackingStore::BufferSHM::description() const
{
#if USE(LIBDRM)
    return { RendererBufferDescription::Type::SharedMemory, m_usage, DRM_FORMAT_ARGB8888, 0 };
#else
    return { };
#endif
}

RefPtr<NativeImage> AcceleratedBackingStore::BufferSHM::asNativeImageForTesting() const
{
    if (!m_bitmap)
        return nullptr;
    return NativeImage::create(m_bitmap->createPlatformImage(BackingStoreCopy::CopyBackingStore));
}

void AcceleratedBackingStore::BufferSHM::release()
{
#if GTK_CHECK_VERSION(4, 16, 0)
    m_texture = nullptr;
#else
    m_surface = nullptr;
#endif
    didRelease();
}

void AcceleratedBackingStore::didCreateDMABufBuffer(RendererBufferIdentifier id, DMABufBufferAttributes&& dmaBufAttributes, RendererBufferFormat::Usage usage)
{
    RefPtr webPage = m_webPage.get();
    if (!webPage)
        return;

    auto size = dmaBufAttributes.size;

#if USE(GBM)
    if (!Display::singleton().glDisplayIsSharedWithGtk()) {
        ASSERT(dmaBufAttributes.fds.size() == 1 && dmaBufAttributes.strides.size() == 1);
        if (RefPtr buffer = BufferGBM::create(*webPage, id, m_surfaceID, size, usage, dmaBufAttributes.fourcc.value, WTF::move(dmaBufAttributes.fds[0]), dmaBufAttributes.strides[0]))
            m_buffers.add(id, WTF::move(buffer));
        return;
    }
#endif

#if GTK_CHECK_VERSION(4, 13, 4)
    if (RefPtr buffer = BufferDMABuf::create(*webPage, id, m_surfaceID, usage, WTF::move(dmaBufAttributes))) {
        m_buffers.add(id, WTF::move(buffer));
        return;
    }
#endif

    if (RefPtr buffer = BufferEGLImage::create(*webPage, id, m_surfaceID, size, usage, WTF::move(dmaBufAttributes)))
        m_buffers.add(id, WTF::move(buffer));
}

void AcceleratedBackingStore::didCreateSHMBuffer(RendererBufferIdentifier id, ShareableBitmap::Handle&& handle)
{
    RefPtr webPage = m_webPage.get();
    if (!webPage)
        return;

    if (auto buffer = BufferSHM::create(*webPage, id, m_surfaceID, ShareableBitmap::create(WTF::move(handle), SharedMemory::Protection::ReadOnly)))
        m_buffers.add(id, WTF::move(buffer));
}

void AcceleratedBackingStore::didDestroyBuffer(RendererBufferIdentifier id)
{
    m_buffers.remove(id);
}

void AcceleratedBackingStore::frame(RendererBufferIdentifier bufferID, Rects&& damageRects, WTF::UnixFileDescriptor&& renderingFenceFD)
{
    ASSERT(!m_pendingBuffer);
    auto* buffer = m_buffers.get(bufferID);
    if (!buffer) {
        frameDone();
        return;
    }

    m_pendingBuffer = buffer;
#if !USE(GTK4)
    // GTK 3 only paints a window with GL if the window already has a GL context when the frame starts. Creating the
    // context while painting this buffer would switch the window to GL in the middle of a frame: GDK creates the
    // EGL window surface but still commits that frame from shared memory, which the compositor rejects when the EGL
    // surface uses explicit sync (NVIDIA). Create it now, before the frame that paints the buffer.
    if (buffer->type() == Buffer::Type::EglImage)
        ensureGLContext();
#endif
    m_pendingDamageRects = WTF::move(damageRects);
    m_fenceMonitor.addFileDescriptor(WTF::move(renderingFenceFD));
}

void AcceleratedBackingStore::frameDone()
{
    if (RefPtr legacyMainFrameProcess = m_legacyMainFrameProcess.get())
        legacyMainFrameProcess->send(Messages::AcceleratedSurface::FrameDone(), m_surfaceID);
}

void AcceleratedBackingStore::realize()
{
    if (!std::exchange(m_needsFrame, false) || m_pendingBuffer)
        return;

    RefPtr webPage = m_webPage.get();
    if (!webPage)
        return;

    if (RefPtr drawingArea = webPage->drawingArea())
        drawingArea->send(Messages::DrawingArea::DidDiscardBackingStore());
}

void AcceleratedBackingStore::unrealize()
{
    if (auto buffer = std::exchange(m_committedBuffer, nullptr)) {
        m_needsFrame = true;
        buffer->release();
    }

    if (m_gdkGLContext && m_gdkGLContext.get() == gdk_gl_context_get_current())
        gdk_gl_context_clear_current();
}

void AcceleratedBackingStore::ensureGLContext()
{
    if (m_gdkGLContext)
        return;

    RefPtr webPage = m_webPage.get();
    if (!webPage)
        return;

    GUniqueOutPtr<GError> error;
#if USE(GTK4)
    m_gdkGLContext = adoptGRef(gdk_surface_create_gl_context(gtk_native_get_surface(gtk_widget_get_native(webPage->viewWidget())), &error.outPtr()));
#else
    m_gdkGLContext = adoptGRef(gdk_window_create_gl_context(gtk_widget_get_window(webPage->viewWidget()), &error.outPtr()));
#endif
    if (!m_gdkGLContext)
        g_error("GDK is not able to create a GL context: %s.", error->message);

    if (!gdk_gl_context_realize(m_gdkGLContext.get(), &error.outPtr()))
        g_error("GDK failed to realize the GL context: %s.", error->message);
}

void AcceleratedBackingStore::update(const LayerTreeContext& context)
{
    if (m_surfaceID == context.contextID)
        return;

    if (m_surfaceID) {
        if (auto buffer = std::exchange(m_pendingBuffer, nullptr)) {
            buffer->discard();
            m_pendingDamageRects = { };
        }

        while (!m_buffers.isEmpty()) {
            auto buffer = m_buffers.takeFirst();
            buffer->invalidate();
        }

        if (RefPtr legacyMainFrameProcess = m_legacyMainFrameProcess.get())
            legacyMainFrameProcess->removeMessageReceiver(Messages::AcceleratedBackingStore::messageReceiverName(), m_surfaceID);
    }

    m_surfaceID = context.contextID;
    if (m_surfaceID && m_webPage) {
        m_legacyMainFrameProcess = m_webPage->legacyMainFrameProcess();
        protect(*m_legacyMainFrameProcess)->addMessageReceiver(Messages::AcceleratedBackingStore::messageReceiverName(), m_surfaceID, *this);
    }
}

bool AcceleratedBackingStore::swapBuffers()
{
    ASSERT(m_pendingBuffer && !m_fenceMonitor.hasFileDescriptor());

    if (m_pendingBuffer->type() == Buffer::Type::EglImage) {
        ensureGLContext();
        gdk_gl_context_make_current(m_gdkGLContext.get());
    }

    if (!m_pendingBuffer->didUpdateContents(m_committedBuffer.get(), std::exchange(m_pendingDamageRects, { }))) {
        m_pendingBuffer->discard();
        m_pendingBuffer = nullptr;
        return false;
    }

    if (m_committedBuffer)
        m_committedBuffer->release();

    m_committedBuffer = WTF::move(m_pendingBuffer);
    return true;
}

#if USE(GTK4)
bool AcceleratedBackingStore::snapshot(GtkSnapshot* gtkSnapshot)
{
    bool hasPendingFrame = m_pendingBuffer && !m_fenceMonitor.hasFileDescriptor();
    bool didSwapBuffers = hasPendingFrame && swapBuffers();

    if (m_committedBuffer) {
        m_committedBuffer->snapshot(gtkSnapshot);
        if (didSwapBuffers)
            frameDone();
    }

    return hasPendingFrame;
}
#else
bool AcceleratedBackingStore::paint(cairo_t* cr, const IntRect& clipRect)
{
    bool hasPendingFrame = m_pendingBuffer && !m_fenceMonitor.hasFileDescriptor();
    bool didSwapBuffers = hasPendingFrame && swapBuffers();

    if (m_committedBuffer) {
        m_committedBuffer->paint(cr, clipRect);
        if (didSwapBuffers)
            frameDone();
    }

    return hasPendingFrame;
}
#endif

RendererBufferDescription AcceleratedBackingStore::bufferDescription() const
{
    auto* buffer = m_committedBuffer ? m_committedBuffer.get() : m_pendingBuffer.get();
    return buffer ? buffer->description() : RendererBufferDescription { };
}

RefPtr<NativeImage> AcceleratedBackingStore::bufferAsNativeImageForTesting() const
{
    if (!m_committedBuffer)
        return nullptr;

    return m_committedBuffer->asNativeImageForTesting();
}

} // namespace WebKit
