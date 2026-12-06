/*
 * Copyright (C) 2016-2022 Apple Inc. All rights reserved.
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

#include <wtf/NeverDestroyed.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

class CaptureDevice {
public:
    enum class DeviceType : uint16_t {
        Unknown     = 1 << 0,
        Microphone  = 1 << 1,
        Speaker     = 1 << 2,
        Camera      = 1 << 3,
        Screen      = 1 << 4,
        Window      = 1 << 5,
        SystemAudio = 1 << 6,
        Canvas      = 1 << 7,
        BrowserTab  = 1 << 8,
    };
    static bool isVideoScreenShare(DeviceType type) { return type == DeviceType::Screen || type == DeviceType::Window || type == DeviceType::BrowserTab; }
    static bool isScreenShare(DeviceType type) { return isVideoScreenShare(type) || type == DeviceType::SystemAudio; }

    CaptureDevice(StringImpl* persistentId, DeviceType type, StringImpl* label, StringImpl* groupId = emptyString(), bool isEnabled = false, bool isDefault = false, bool isMock = false, bool isEphemeral = false)
        : m_persistentId(persistentId)
        , m_type(type)
        , m_label(label)
        , m_groupId(groupId)
        , m_enabled(isEnabled)
        , m_default(isDefault)
        , m_isMockDevice(isMock)
        , m_isEphemeral(isEphemeral || isScreenShare(m_type))
    {
    }

    CaptureDevice() = default;

    void setPersistentId(StringImpl* persistentId) { m_persistentId = persistentId; }
    const RefPtr<StringImpl>& persistentId() const LIFETIME_BOUND { return m_persistentId; }

    void setLabel(StringImpl* label) { m_label = label; }
    const RefPtr<StringImpl>& label() const LIFETIME_BOUND
    {
        static NeverDestroyed<RefPtr<StringImpl>> airPods(MAKE_STATIC_STRING_IMPL("AirPods"));

        if ((m_type == DeviceType::Microphone || m_type == DeviceType::Speaker) && contains(m_label, airPods.get()))
            return airPods;

        return m_label;
    }

    void setGroupId(StringImpl* groupId) { m_groupId = groupId; }
    const RefPtr<StringImpl>& groupId() const LIFETIME_BOUND { return isEmpty(m_groupId) ? m_persistentId : m_groupId; }

    DeviceType type() const { return m_type; }

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled) { m_enabled = enabled; }

    bool isDefault() const { return m_default; }
    void setIsDefault(bool isDefault) { m_default = isDefault; }

    bool isMockDevice() const { return m_isMockDevice; }
    void setIsMockDevice(bool isMockDevice) { m_isMockDevice = isMockDevice; }

    bool isEphemeral() const { return m_isEphemeral; }
    void setIsEphemeral(bool isEphemeral) { m_isEphemeral = isEphemeral; }

    bool isInputDevice() const
    {
        return m_type == DeviceType::Microphone || m_type == DeviceType::Camera;
    }

    bool isSpeakerDevice() const
    {
        return m_type == DeviceType::Speaker;
    }

    explicit operator bool() const { return m_type != DeviceType::Unknown; }

    CaptureDevice isolatedCopy() &&;

protected:
    RefPtr<StringImpl> m_persistentId;
    DeviceType m_type { DeviceType::Unknown };
    RefPtr<StringImpl> m_label;
    RefPtr<StringImpl> m_groupId;
    bool m_enabled { false };
    bool m_default { false };
    bool m_isMockDevice { false };
    bool m_isEphemeral { false };
};

inline bool haveDevicesChanged(const Vector<CaptureDevice>& oldDevices, const Vector<CaptureDevice>& newDevices)
{
    if (oldDevices.size() != newDevices.size())
        return true;

    for (auto& newDevice : newDevices) {
        if (newDevice.type() != CaptureDevice::DeviceType::Camera && newDevice.type() != CaptureDevice::DeviceType::Microphone)
            continue;

        auto index = oldDevices.findIf([&newDevice](auto& oldDevice) {
            return equal(newDevice.persistentId(), oldDevice.persistentId()) && newDevice.enabled() != oldDevice.enabled();
        });

        if (index == notFound)
            return true;
    }

    return false;
}

inline CaptureDevice CaptureDevice::isolatedCopy() &&
{
    return {
        WTF::isolatedCopy(WTF::move(m_persistentId)),
        m_type,
        WTF::isolatedCopy(WTF::move(m_label)),
        WTF::isolatedCopy(WTF::move(m_groupId)),
        m_enabled,
        m_default,
        m_isMockDevice,
        m_isEphemeral
    };
}

} // namespace WebCore
