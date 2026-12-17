/*
 * Copyright (C) 2020 Igalia S.L. All rights reserved.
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

#include "JSValueInWrappedObject.h"
#include "WebXRRigidTransform.h"
#include "XREye.h"
#include <JavaScriptCore/Forward.h>
#include <wtf/Ref.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace WebCore {

class WebXRFrame;
class WebXRRigidTransform;
class WebXRSession;

// https://immersive-web.github.io/webxr/#xrview-underlying-view
class UnderlyingView : public RefCounted<UnderlyingView> {
public:
    static Ref<UnderlyingView> create() { return adoptRef(*new UnderlyingView); }

    double requestedViewportScale { 1.0 };
    double currentViewportScale { 1.0 };

private:
    UnderlyingView() = default;
};

class WebXRView : public RefCounted<WebXRView> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(WebXRView, WEBCORE_EXPORT);
public:
    WEBCORE_EXPORT static Ref<WebXRView> create(Ref<WebXRFrame>&&, XREye, const unsigned index, Ref<UnderlyingView>&&, Ref<WebXRRigidTransform>&&, Ref<Float32Array>&&);
    WEBCORE_EXPORT ~WebXRView();

    const WebXRFrame& frame() const LIFETIME_BOUND { return m_frame.get(); }
    XREye eye() const { return m_eye; }
    unsigned index() const { return m_index; }
    const Float32Array& projectionMatrix() const LIFETIME_BOUND { return m_projection.get(); }
    const WebXRRigidTransform& transform() const LIFETIME_BOUND { return m_transform.get(); }

    std::optional<double> recommendedViewportScale() const;
    void requestViewportScale(std::optional<double>);

    double requestedViewportScale() const { return m_underlyingView->requestedViewportScale; }
    double currentViewportScale() const { return m_underlyingView->currentViewportScale; }
    void setCurrentViewportScale(double scale) { m_underlyingView->currentViewportScale = scale; }
    bool isViewportModifiable() const { return m_viewportModifiable; }
    void setViewportModifiable(bool modifiable) { m_viewportModifiable = modifiable; }

    JSValueInWrappedObject& cachedProjectionMatrix() LIFETIME_BOUND { return m_cachedProjectionMatrix; }

private:
    WebXRView(Ref<WebXRFrame>&&, XREye, const unsigned index, Ref<UnderlyingView>&&, Ref<WebXRRigidTransform>&&, Ref<Float32Array>&&);

    const Ref<WebXRFrame> m_frame;
    XREye m_eye;
    const unsigned m_index;
    const Ref<UnderlyingView> m_underlyingView;
    const Ref<WebXRRigidTransform> m_transform;
    const Ref<Float32Array> m_projection;
    bool m_viewportModifiable { false };
    JSValueInWrappedObject m_cachedProjectionMatrix;
};

} // namespace WebCore

#endif // ENABLE(WEBXR)
