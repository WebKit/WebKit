/*
 * Copyright (C) 2011-2020 Apple Inc. All rights reserved.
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

#include "APIObject.h"
#include "GeolocationIdentifier.h"
#include <WebCore/AccuracyMode.h>
#include <WebCore/RegistrableDomain.h>
#include <optional>
#include <wtf/Function.h>
#include <wtf/WeakPtr.h>

namespace WebKit {

class GeolocationPermissionRequestManagerProxy;
class WebProcessProxy;

class GeolocationPermissionRequestProxy : public RefCounted<GeolocationPermissionRequestProxy> {
public:
    static Ref<GeolocationPermissionRequestProxy> create(GeolocationPermissionRequestManagerProxy& manager, GeolocationIdentifier geolocationID, WebProcessProxy& process, WebCore::RegistrableDomain&& registrableDomain)
    {
        return adoptRef(*new GeolocationPermissionRequestProxy(manager, geolocationID, process, WTF::move(registrableDomain)));
    }

    void allow(WebCore::AccuracyMode);
    void deny();

    NODELETE void invalidate();

    NODELETE WebProcessProxy* process() const;
    const WebCore::RegistrableDomain& registrableDomain() const LIFETIME_BOUND { return m_registrableDomain; }

private:
    GeolocationPermissionRequestProxy(GeolocationPermissionRequestManagerProxy&, GeolocationIdentifier, WebProcessProxy&, WebCore::RegistrableDomain&&);

    WeakPtr<GeolocationPermissionRequestManagerProxy> m_manager;
    GeolocationIdentifier m_geolocationID;
    WeakPtr<WebProcessProxy> m_process;
    WebCore::RegistrableDomain m_registrableDomain;
};

class GeolocationPermissionRequest : public API::ObjectImpl<API::Object::Type::GeolocationPermissionRequest> {
public:
    static Ref<GeolocationPermissionRequest> create(Function<void(std::optional<WebCore::AccuracyMode>)>&& completionHandler)
    {
        return adoptRef(*new GeolocationPermissionRequest(WTF::move(completionHandler)));
    }
    
    void allow(WebCore::AccuracyMode grantedAccuracyMode = WebCore::AccuracyMode::Precise) { m_completionHandler(grantedAccuracyMode); }
    void deny() { m_completionHandler(std::nullopt); }

private:
    GeolocationPermissionRequest(Function<void(std::optional<WebCore::AccuracyMode>)>&& completionHandler)
        : m_completionHandler(WTF::move(completionHandler))
    { }
    
    Function<void(std::optional<WebCore::AccuracyMode>)> m_completionHandler;
};

} // namespace WebKit

SPECIALIZE_TYPE_TRAITS_BEGIN(WebKit::GeolocationPermissionRequest)
static bool isType(const API::Object& object) { return object.type() == API::Object::Type::GeolocationPermissionRequest; }
SPECIALIZE_TYPE_TRAITS_END()
