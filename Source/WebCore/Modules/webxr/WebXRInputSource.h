/*
 * Copyright (C) 2020 Igalia S.L. All rights reserved.
 * Copyright (C) 2021-2025 Apple, Inc. All rights reserved.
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

#if ENABLE(WEBXR)

#include "GCRootedContainers.h"
#include "PlatformXR.h"
#include "WebXRGamepad.h"
#include "WebXRInputSpace.h"
#include "XRHandedness.h"
#include "XRTargetRayMode.h"
#include <wtf/Ref.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RefPtr.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

#if ENABLE(WEBXR_HANDS)
#include "WebXRHand.h"
#endif

namespace WebCore {

#if ENABLE(GAMEPAD)
class Gamepad;
#endif
class XRInputSourceEvent;
class WebXRHand;
class WebXRInputSpace;

class WebXRInputSource : public RefCountedAndCanMakeWeakPtr<WebXRInputSource> {
    WTF_MAKE_TZONE_ALLOCATED(WebXRInputSource);
public:
    using InputSource = PlatformXR::FrameData::InputSource;
    using InputSourceButton = PlatformXR::FrameData::InputSourceButton;

    static Ref<WebXRInputSource> create(Document&, WebXRSession&, MonotonicTime timestamp, const InputSource&);
    ~WebXRInputSource();

    PlatformXR::InputSourceHandle handle() const { return m_source.handle; }
    XRHandedness handedness() const { return m_source.handedness; }
    XRTargetRayMode targetRayMode() const { return m_source.targetRayMode; };
    WebXRSpace& targetRaySpace() const LIFETIME_BOUND { return m_targetRaySpace.get(); };
    WebXRSpace* gripSpace() const LIFETIME_BOUND { return m_gripSpace.get(); }
    const Vector<String>& profiles() const LIFETIME_BOUND { return m_source.profiles; };
    MonotonicTime connectTime() const { return m_connectTime; }
#if ENABLE(GAMEPAD)
    Gamepad* gamepad() const LIFETIME_BOUND { return m_gamepad.ptr(); }
#endif

#if ENABLE(WEBXR_HANDS)
    WebXRHand* hand() const LIFETIME_BOUND { return m_hand.get(); }
#endif

    void update(MonotonicTime timestamp, const InputSource&);
    bool requiresInputSourceChange(const InputSource&);
    void disconnect();

    void pollEvents(GCRootedVector<XRInputSourceEvent*>&);

    // For GC reachablitiy.
    NODELETE WebXRSession* session();

private:
    WebXRInputSource(Document&, WebXRSession&, MonotonicTime timestamp, const InputSource&);

    WeakPtr<WebXRSession> m_session;
    InputSource m_source;
    const Ref<WebXRInputSpace> m_targetRaySpace;
    RefPtr<WebXRInputSpace> m_gripSpace;
    MonotonicTime m_connectTime;
    bool m_connected { true };
#if ENABLE(GAMEPAD)
    const Ref<Gamepad> m_gamepad;
#endif

#if ENABLE(WEBXR_HANDS)
    const RefPtr<WebXRHand> m_hand;
#endif

    bool m_selectStarted { false };
    bool m_squeezeStarted { false };
};

} // namespace WebCore

#endif // ENABLE(WEBXR)
