/*
 * Copyright (C) 2023 Igalia S.L.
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

#include "config.h"
#include "DisplayVBlankMonitorDRM.h"

#if USE(LIBDRM)

#include "Logging.h"
#include <WebCore/PlatformDisplay.h>
#include <chrono>
#include <errno.h>
#include <fcntl.h>
#include <thread>
#include <wtf/SafeStrerror.h>
#include <wtf/Threading.h>
#include <wtf/Vector.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#if PLATFORM(GTK)
#include "ScreenManager.h"
#include <wtf/text/StringCommon.h>
#include <wtf/text/StringToIntegerConversion.h>
#endif

namespace WebKit {

#if PLATFORM(GTK)
static std::optional<std::pair<uint32_t, uint32_t>> findCrtc(int fd, const Screen& screen)
{
    drmModeRes* resources = drmModeGetResources(fd);
    if (!resources)
        return std::nullopt;

    const auto sizeMM = screen.physicalSize();
    uint32_t widthMM = sizeMM.width();
    uint32_t heightMM = sizeMM.height();
    const auto connectorName = screen.connector();
    const auto connectorNameSpan = connectorName.span();
    const auto dash = reverseFind(connectorNameSpan, u8'-');
    const auto connectorTypeID = dash != notFound ? parseInteger<uint32_t>(connectorNameSpan.subspan(dash + 1)) : std::nullopt;

    Vector<drmModeConnector*, 1> connectors;
    for (uint32_t connectorId : unsafeMakeSpan(resources->connectors, resources->count_connectors)) {
        auto* connector = drmModeGetConnector(fd, connectorId);
        if (!connector)
            continue;

        if (connector->connection != DRM_MODE_CONNECTED || !connector->encoder_id || !connector->count_modes) {
            drmModeFreeConnector(connector);
            continue;
        }

        if (!connectorName.isEmpty()) {
            const auto connectorTypeName = UTF8CStringView::unsafeFromUTF8(drmModeGetConnectorTypeName(connector->connector_type));
            if (!connectorTypeID || *connectorTypeID != connector->connector_type_id || !equalSpans(connectorNameSpan.first(dash), connectorTypeName.span())) {
                drmModeFreeConnector(connector);
                continue;
            }
        } else if (widthMM != connector->mmWidth || heightMM != connector->mmHeight) {
            drmModeFreeConnector(connector);
            continue;
        }

        connectors.append(connector);
    }

    if (connectors.isEmpty()) {
        drmModeFreeResources(resources);
        return std::nullopt;
    }

    std::optional<std::pair<uint32_t, uint32_t>> returnValue;

    // FIXME: if there are multiple connectors, check other properties.
    if (drmModeEncoder* encoder = drmModeGetEncoder(fd, connectors[0]->encoder_id)) {
        const auto crtcIds = unsafeMakeSpan(resources->crtcs, resources->count_crtcs);
        for (unsigned i = 0; i < crtcIds.size(); ++i) {
            if (crtcIds[i] == encoder->crtc_id) {
                returnValue = { i, screen.refreshRate() };
                break;
            }
        }
        drmModeFreeEncoder(encoder);
    }

    while (!connectors.isEmpty())
        drmModeFreeConnector(connectors.takeLast());

    drmModeFreeResources(resources);

    return returnValue;
}
#elif PLATFORM(WPE)
static std::optional<std::pair<uint32_t, uint32_t>> findCrtc(int fd)
{
    drmModeRes* resources = drmModeGetResources(fd);
    if (!resources)
        return std::nullopt;

    // Get the first active connector.
    drmModeConnector* connector = nullptr;
    for (uint32_t connectorId : unsafeMakeSpan(resources->connectors, resources->count_connectors)) {
        connector = drmModeGetConnector(fd, connectorId);
        if (!connector)
            continue;

        if (connector->connection == DRM_MODE_CONNECTED && connector->encoder_id && connector->count_modes)
            break;

        drmModeFreeConnector(connector);
        connector = nullptr;
    }

    if (!connector) {
        drmModeFreeResources(resources);
        return std::nullopt;
    }

    auto modeRefreshRate = [](const drmModeModeInfo* info) -> uint32_t {
        uint64_t refresh = (info->clock * 1000000LL / info->htotal + info->vtotal / 2) / info->vtotal;
        if (info->flags & DRM_MODE_FLAG_INTERLACE)
            refresh *= 2;
        if (info->flags & DRM_MODE_FLAG_DBLSCAN)
            refresh /= 2;
        if (info->vscan > 1)
            refresh /= info->vscan;
        return refresh;
    };

    std::optional<std::pair<uint32_t, uint32_t>> returnValue;
    if (drmModeEncoder* encoder = drmModeGetEncoder(fd, connector->encoder_id)) {
        const auto crtcIds = unsafeMakeSpan(resources->crtcs, resources->count_crtcs);
        for (unsigned i = 0; i < crtcIds.size(); ++i) {
            if (crtcIds[i] == encoder->crtc_id) {
                if (drmModeCrtc* crtc = drmModeGetCrtc(fd, crtcIds[i])) {
                    returnValue = { i, modeRefreshRate(&crtc->mode) / 1000 };
                    drmModeFreeCrtc(crtc);
                    break;
                }
            }
        }
        drmModeFreeEncoder(encoder);
    }

    drmModeFreeConnector(connector);
    drmModeFreeResources(resources);

    return returnValue;
}
#endif

struct DrmNodeWithCrtc {
    UnixFileDescriptor drmNodeFd;
    std::pair<uint32_t, uint32_t> crtcInfo;
};

#if PLATFORM(GTK)
static std::optional<DrmNodeWithCrtc> findDrmNodeWithCrtc(const Screen& screen)
#else
static std::optional<DrmNodeWithCrtc> findDrmNodeWithCrtc()
#endif
{
    std::array<drmDevicePtr, 64> devices;
    const int devicesNum = drmGetDevices2(0, devices.data(), devices.size());
    if (devicesNum <= 0)
        return { };
    for (int i = 0; i < devicesNum; i++) {
        if (!(devices[i]->available_nodes & (1 << DRM_NODE_PRIMARY)))
            continue;
        auto fd = UnixFileDescriptor { open(devices[i]->nodes[DRM_NODE_PRIMARY], O_RDWR | O_CLOEXEC), UnixFileDescriptor::Adopt };
        if (!fd)
            continue;
        std::optional<std::pair<uint32_t, uint32_t>> crtcInfo;
#if PLATFORM(GTK)
        crtcInfo = findCrtc(fd.value(), screen);
#else
        crtcInfo = findCrtc(fd.value());
#endif
        if (crtcInfo) {
            drmFreeDevices(devices.data(), devicesNum);
            return DrmNodeWithCrtc { WTF::move(fd), *crtcInfo };
        }
    }
    drmFreeDevices(devices.data(), devicesNum);
    return { };
}

static int crtcBitmaskForIndex(uint32_t crtcIndex)
{
    if (crtcIndex > 1)
        return ((crtcIndex << DRM_VBLANK_HIGH_CRTC_SHIFT) & DRM_VBLANK_HIGH_CRTC_MASK);
    if (crtcIndex > 0)
        return DRM_VBLANK_SECONDARY;
    return 0;
}

std::unique_ptr<DisplayVBlankMonitor> DisplayVBlankMonitorDRM::create(PlatformDisplayID displayID)
{
#if PLATFORM(GTK)
    RefPtr screen = ScreenManager::singleton().screen(displayID);
    if (!screen) {
        RELEASE_LOG_FAULT(DisplayLink, "Could not create a vblank monitor for display %u: no screen found", displayID);
        return nullptr;
    }
#endif

    std::optional<DrmNodeWithCrtc> drmNodeWithCrtcInfo;
#if PLATFORM(GTK)
    drmNodeWithCrtcInfo = findDrmNodeWithCrtc(*screen);
#elif PLATFORM(WPE)
    drmNodeWithCrtcInfo = findDrmNodeWithCrtc();
#endif
    if (!drmNodeWithCrtcInfo) {
        RELEASE_LOG_FAULT(DisplayLink, "Could not create a vblank monitor for display %u: no drm node with CRTC found", displayID);
        return nullptr;
    }

    auto crtcBitmask = crtcBitmaskForIndex(drmNodeWithCrtcInfo->crtcInfo.first);

    drmVBlank vblank;
    vblank.request.type = static_cast<drmVBlankSeqType>(DRM_VBLANK_RELATIVE | crtcBitmask);
    vblank.request.sequence = 0;
    vblank.request.signal = 0;
    if (drmWaitVBlank(drmNodeWithCrtcInfo->drmNodeFd.value(), &vblank)) {
        RELEASE_LOG_FAULT(DisplayLink, "Could not create a vblank monitor for display %u: drmWaitVBlank failed: %s", displayID, safeStrerror(errno));
        return nullptr;
    }

    return makeUnique<DisplayVBlankMonitorDRM>(drmNodeWithCrtcInfo->crtcInfo.second, WTF::move(drmNodeWithCrtcInfo->drmNodeFd), crtcBitmask);
}

DisplayVBlankMonitorDRM::DisplayVBlankMonitorDRM(unsigned refreshRate, UnixFileDescriptor&& fd, int crtcBitmask)
    : DisplayVBlankMonitorThreaded(refreshRate)
    , m_fd(WTF::move(fd))
    , m_crtcBitmask(crtcBitmask)
{
}

bool DisplayVBlankMonitorDRM::waitForVBlank()
{
    if (m_useTimer) {
        // vblank events don't work for this CRTC, pace the display link with the refresh rate instead.
        auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(1.0 / std::max(refreshRate(), 1u)));
        m_nextTimerVBlank = std::max(m_nextTimerVBlank + period, std::chrono::steady_clock::now());
        std::this_thread::sleep_until(m_nextTimerVBlank);
        return true;
    }

    drmVBlank vblank;
    vblank.request.type = static_cast<drmVBlankSeqType>(DRM_VBLANK_RELATIVE | m_crtcBitmask);
    vblank.request.sequence = 1;
    vblank.request.signal = 0;
    if (!drmWaitVBlank(m_fd.value(), &vblank))
        return true;

    // drmWaitVBlank() returns -1 on failure and sets errno. Save it before anything else can change it.
    int error = errno;
    switch (error) {
    case EINVAL:
    case EPERM:
        // This can happen when the screen is suspended and the web view hasn't noticed it.
        // The kernel reports EINVAL when vblank handling is disabled for the CRTC.
        // The display link should be stopped in those cases, but since it isn't, we can at
        // least sleep for a while pretending the screen is on.
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        return true;
    case EBUSY:
        // The kernel gave up waiting for the vblank (it waits up to 3 seconds). Some drivers
        // never signal vblank events for a CRTC, for instance msm with command mode DSI panels,
        // so waiting again would stall the display link for seconds on every frame.
        RELEASE_LOG_FAULT(DisplayLink, "Timed out waiting for vblank, falling back to a timer at %u Hz", refreshRate());
        m_useTimer = true;
        m_nextTimerVBlank = std::chrono::steady_clock::now();
        return true;
    default:
        RELEASE_LOG_FAULT(DisplayLink, "drmWaitVBlank failed: %s", safeStrerror(error));
        return false;
    }
}

} // namespace WebKit

#endif // USE(LIBDRM)
