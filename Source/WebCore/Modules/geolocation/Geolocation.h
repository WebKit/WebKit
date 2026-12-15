/*
 * Copyright (C) 2008-2026 Apple Inc. All rights reserved.
 * Copyright 2010, The Android Open Source Project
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

#if ENABLE(GEOLOCATION)

#include <WebCore/ActiveDOMObject.h>
#include <WebCore/ContextDestructionObserver.h>
#include <WebCore/Document.h>
#include <WebCore/GeolocationPosition.h>
#include <WebCore/GeolocationPositionError.h>
#include <WebCore/PositionCallback.h>
#include <WebCore/PositionErrorCallback.h>
#include <WebCore/PositionOptions.h>
#include <WebCore/ScriptWrappable.h>
#include <WebCore/Timer.h>
#include <wtf/CheckedRef.h>
#include <wtf/HashSet.h>
#include <wtf/OrderedHashMap.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>

namespace WebCore {

class GeoNotifier;
class GeolocationError;
class LocalFrame;
class Navigator;
class Page;
class ScriptExecutionContext;
class SecurityOrigin;
struct PositionOptions;

class Geolocation final : public RefCounted<Geolocation>, public ScriptWrappable, public ActiveDOMObject {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(Geolocation, WEBCORE_EXPORT);
    friend class GeoNotifier;
public:
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

    static Ref<Geolocation> create(Navigator&);
    WEBCORE_EXPORT ~Geolocation();

    WEBCORE_EXPORT void resetAllGeolocationPermission();
    NODELETE Document* document() const;

    void getCurrentPosition(Ref<PositionCallback>&&, RefPtr<PositionErrorCallback>&&, PositionOptions&&);
    int watchPosition(Ref<PositionCallback>&&, RefPtr<PositionErrorCallback>&&, PositionOptions&&);
    void clearWatch(int watchID);

    WEBCORE_EXPORT void setIsAllowed(bool, const String& authorizationToken, AccuracyMode = AccuracyMode::Precise);
    const String& authorizationToken() const LIFETIME_BOUND { return m_authorizationToken; }
    WEBCORE_EXPORT void resetIsAllowed();
    bool isAllowed() const { return m_permissionState == PermissionState::Granted; }
    AccuracyMode pendingRequestedAccuracyMode() const { return m_pendingRequestedAccuracyMode; }
    AccuracyMode grantedAccuracyMode() const { return m_grantedAccuracyMode; }

    bool hasBeenRequested() const { return m_hasBeenRequested; }

    void positionChanged();
    void setError(GeolocationError&);
    bool shouldBlockGeolocationRequests();

    NODELETE Navigator* navigator();
    NODELETE WEBCORE_EXPORT LocalFrame* frame() const;

private:
    explicit Geolocation(Navigator&);

    GeolocationPosition* lastPosition();

    // ActiveDOMObject.
    void stop() override;
    void suspend(ReasonForSuspension) override;
    void resume() override;

    bool isDenied() const { return m_permissionState == PermissionState::Denied; }

    NODELETE Page* page() const;
    SecurityOrigin* securityOrigin() const;

    typedef Vector<Ref<GeoNotifier>> GeoNotifierVector;
    typedef HashSet<Ref<GeoNotifier>> GeoNotifierSet;

    class Watchers {
    public:
        bool add(int id, Ref<GeoNotifier>&&);
        GeoNotifier* find(int id);
        void remove(int id);
        void remove(GeoNotifier*);
        NODELETE bool contains(GeoNotifier*) const;
        void clear();
        NODELETE bool isEmpty() const;
        void getNotifiersVector(GeoNotifierVector&) const;
    private:
        typedef OrderedHashMap<int, Ref<GeoNotifier>> IdToNotifierMap;
        IdToNotifierMap m_idToNotifierMap;
    };

    bool hasListeners() const { return !m_oneShots.isEmpty() || !m_watchers.isEmpty(); }

    void sendError(GeoNotifierVector&, GeolocationPositionError&);
    void sendPosition(GeoNotifierVector&, GeolocationPosition&);

    static void extractNotifiersWithCachedPosition(GeoNotifierVector& notifiers, GeoNotifierVector* cached);
    static void copyToSet(const GeoNotifierVector&, GeoNotifierSet&);

    static void stopTimer(GeoNotifierVector&);
    void stopTimersForOneShots();
    void stopTimersForWatchers();
    void stopTimers();

    void cancelRequests(GeoNotifierVector&);
    void cancelAllRequests();

    void makeSuccessCallbacks(GeolocationPosition&);
    void handleError(GeolocationPositionError&);

    void requestPermission(AccuracyMode);
    void revokeAuthorizationTokenIfNecessary();

    bool startUpdating(GeoNotifier&);
    void stopUpdating();

    void handlePendingPermissionNotifiers();
    void startUpdatingOrSetFatalError(GeoNotifier&);

    void startRequest(GeoNotifier&);

    void fatalErrorOccurred(GeoNotifier&);
    void requestTimedOut(GeoNotifier&);
    void requestUsesCachedPosition(GeoNotifier&);
    bool haveSuitableCachedPosition(const PositionOptions&);
    void makeCachedPositionCallbacks();

    void resumeTimerFired();

    enum class PermissionState : uint8_t { Unknown, Granted, Denied };
    enum class PromptState : bool { None, InProgress };

    WeakPtr<Navigator> m_navigator;
    GeoNotifierSet m_oneShots;
    Watchers m_watchers;
    GeoNotifierSet m_pendingForPermissionNotifiers;
    RefPtr<GeolocationPosition> m_lastPosition;
    String m_authorizationToken;
    RefPtr<GeolocationPositionError> m_errorWaitingForResume;
    Timer m_resumeTimer;
    GeoNotifierSet m_requestsAwaitingCachedPosition;

    PermissionState m_permissionState { PermissionState::Unknown };
    PromptState m_promptState { PromptState::None };
    AccuracyMode m_pendingRequestedAccuracyMode { AccuracyMode::Precise };
    AccuracyMode m_grantedAccuracyMode { AccuracyMode::Precise };
    bool m_hasBeenRequested { false };
    bool m_isSuspended { false };
    bool m_resetOnResume { false };
    bool m_hasChangedPosition { false };
};
    
} // namespace WebCore

#endif // ENABLE(GEOLOCATION)
