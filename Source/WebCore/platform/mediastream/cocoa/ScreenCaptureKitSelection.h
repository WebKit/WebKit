/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#if HAVE(SCREEN_CAPTURE_KIT)

#include <WebCore/CaptureDevice.h>
#include <wtf/Function.h>
#include <wtf/Noncopyable.h>
#include <wtf/RetainPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/WTFString.h>

OBJC_CLASS SCContentFilter;

namespace WebCore {

class ScreenCaptureKitSelection final {
    WTF_MAKE_TZONE_ALLOCATED(ScreenCaptureKitSelection);
    WTF_MAKE_NONCOPYABLE(ScreenCaptureKitSelection);
    WTF_MAKE_NONMOVABLE(ScreenCaptureKitSelection);
public:
    enum class State : uint8_t { Unmuted, Muted, Ended };
    using StateChangeHandler = Function<void(State)>;

    static std::unique_ptr<ScreenCaptureKitSelection> create(RetainPtr<SCContentFilter>&& filter, RefPtr<StringImpl>&& deviceID, CaptureDevice::DeviceType deviceType, StateChangeHandler&& stateChangeHandler)
    {
        return std::unique_ptr<ScreenCaptureKitSelection>(new ScreenCaptureKitSelection(WTF::move(filter), WTF::move(deviceID), deviceType, WTF::move(stateChangeHandler)));
    }

    ~ScreenCaptureKitSelection() { end(); }

    void setMuted(bool isMuted)
    {
        ASSERT(m_stateChangeHandler);
        if (!m_stateChangeHandler || m_isMuted == isMuted)
            return;

        m_isMuted = isMuted;
        m_stateChangeHandler(isMuted ? State::Muted : State::Unmuted);
    }

    void end()
    {
        if (auto stateChangeHandler = std::exchange(m_stateChangeHandler, nullptr))
            stateChangeHandler(State::Ended);
    }

    SCContentFilter* contentFilter() const { return m_filter.get(); }
    const RefPtr<StringImpl>& deviceID() const { return m_deviceID; }
    CaptureDevice::DeviceType deviceType() const { return m_deviceType; }

    void setFilter(RetainPtr<SCContentFilter>&& filter) { m_filter = WTF::move(filter); }

private:
    ScreenCaptureKitSelection(RetainPtr<SCContentFilter>&& filter, RefPtr<StringImpl>&& deviceID, CaptureDevice::DeviceType deviceType, StateChangeHandler&& stateChangeHandler)
        : m_filter(WTF::move(filter))
        , m_deviceID(WTF::move(deviceID))
        , m_deviceType(deviceType)
        , m_stateChangeHandler(WTF::move(stateChangeHandler))
    {
    }

    RetainPtr<SCContentFilter> m_filter;
    const RefPtr<StringImpl> m_deviceID;
    const CaptureDevice::DeviceType m_deviceType { CaptureDevice::DeviceType::Unknown };
    StateChangeHandler m_stateChangeHandler;
    bool m_isMuted { false };
};

} // namespace WebCore

#endif // HAVE(SCREEN_CAPTURE_KIT)
