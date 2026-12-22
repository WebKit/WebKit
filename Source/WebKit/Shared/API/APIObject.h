/*
 * Copyright (C) 2010-2017 Apple Inc. All rights reserved.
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

#include "WebKitSharedExportMacros.h"
#include <wtf/Platform.h>

#include <wtf/HashTable.h>
#include <wtf/Noncopyable.h>
#include <wtf/RefCounted.h>
#include <wtf/RefPtr.h>
#include <wtf/SwiftBridging.h>
#include <wtf/ThreadSafeRefCounted.h>

#if PLATFORM(COCOA)
#include "WKFoundation.h"
#ifdef __OBJC__
#include "WKObject.h"
#include <wtf/RetainPtr.h>
#endif
#include <wtf/HashMap.h>
#endif

#define DELEGATE_REF_COUNTING_TO_COCOA PLATFORM(COCOA)

namespace API {

class Object
#if !DELEGATE_REF_COUNTING_TO_COCOA
    : public ThreadSafeRefCounted<Object>
#endif
{
    WTF_MAKE_NONCOPYABLE(Object);
public:
    enum class Type : uint8_t {
        // Base types
        Null = 0,
        Array,
        AuthenticationChallenge,
        AuthenticationDecisionListener,
        CaptionUserPreferencesTestingModeToken,
        ContextMenuItem,
        Credential,
        Data,
        Dictionary,
        Error,
        FrameHandle,
        Image,
        PageHandle,
        ProtectionSpace,
        ResourceLoadInfo,
        SecurityOrigin,
        SessionState,
        String,
        TargetedElementInfo,
        TargetedElementRequest,
        URL,
        URLRequest,
        URLResponse,
        UserContentURLPattern,
        UserScript,
        UserStyleSheet,
        WebArchive,
        WebArchiveResource,

        // Base numeric types
        Boolean,
        Double,
        UInt64,
        Int64,
        
        // Geometry types
        Point,
        Size,
        Rect,
        
        // UIProcess types
#if ENABLE(APPLICATION_MANIFEST)
        ApplicationManifest,
#endif
        Attachment,
        AutomationSession,
        BackForwardList,
        BackForwardListItem,
        ContentRuleList,
        ContentRuleListAction,
        ContentRuleListStore,
        ContentWorld,
        ContentWorldConfiguration,
#if PLATFORM(IOS_FAMILY)
        ContextMenuElementInfo,
#endif
#if PLATFORM(MAC)
        ContextMenuElementInfoMac,
#endif
        ContextMenuListener,
        CustomHeaderFields,
        DataTask,
        DebuggableInfo,
        Download,
        Feature,
        FormInfo,
        FormSubmissionListener,
        Frame,
        FrameInfo,
        FramePolicyListener,
        FrameTreeNode,
        GeolocationManager,
        GeolocationPermissionRequest,
        HTTPCookieStore,
        HitTestResult,
        JSHandle,
        GeolocationPosition,
        GrammarDetail,
        IconDatabase,
        Inspector,
        InspectorConfiguration,
#if ENABLE(INSPECTOR_EXTENSIONS)
        InspectorExtension,
#endif
        MessageListener,
        Navigation,
        NavigationAction,
        NavigationData,
        NavigationResponse,
        Notification,
        NotificationManager,
        NotificationPermissionRequest,
        OpenPanelParameters,
        Page,
        PageConfiguration,
        PageGroup,
        ProcessPool,
        ProcessPoolConfiguration,
        Preferences,
        RequestStorageAccessConfirmResultListener,
        ResourceLoadStatisticsFirstParty,
        ResourceLoadStatisticsThirdParty,
        RunBeforeUnloadConfirmPanelResultListener,
        RunJavaScriptAlertResultListener,
        RunJavaScriptConfirmResultListener,
        RunJavaScriptPromptResultListener,
        ScriptMessage,
        SerializedNode,
        TextChecker,
        TextRun,
        URLSchemeTask,
        UserContentController,
        UserInitiatedAction,
        UserMediaPermissionCheck,
        UserMediaPermissionRequest,
        VisitedLinkStore,
#if ENABLE(WK_WEB_EXTENSIONS)
        WebExtension,
        WebExtensionAction,
        WebExtensionCommand,
        WebExtensionContext,
        WebExtensionController,
        WebExtensionControllerConfiguration,
        WebExtensionDataRecord,
        WebExtensionMatchPattern,
        WebExtensionMessagePort,
#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
        WebExtensionSidebar,
#endif
#endif
        WebPushDaemonConnection,
        WebPushMessage,
        WebPushSubscriptionData,
        WebsiteDataRecord,
        WebsiteDataStore,
        WebsiteDataStoreConfiguration,
        WebsitePolicies,
        WindowFeatures,
        CompletionListener,

#if ENABLE(WEB_AUTHN)
        WebAuthenticationAssertionResponse,
        WebAuthenticationPanel,
#endif

        MediaKeySystemPermissionCallback,
        QueryPermissionResultCallback,

        // Bundle types
        Bundle,
        BundleCSSStyleDeclarationHandle,
        BundleDOMWindowExtension,
        BundleFrame,
        BundleHitTestResult,
        BundleNodeHandle,
        BundlePage,
        BundlePageBanner,
        BundlePageOverlay,
        BundleRangeHandle,
        BundleScriptWorld,

        // Platform specific
        EditCommandProxy,
        View,
    };

    virtual ~Object() = default;

    virtual Type type() const = 0;

#if DELEGATE_REF_COUNTING_TO_COCOA
#ifdef __OBJC__
    template<typename T, typename... Args>
    static void constructInWrapper(id <WKObject> wrapper, Args&&... args)
    {
        apiObjectsUnderConstruction().add(&wrapper._apiObject, (__bridge CFTypeRef)wrapper);
        new (&wrapper._apiObject) T(std::forward<Args>(args)...);
    }

    id CLANG_POINTER_CONVERSION wrapper() const { return (__bridge id)m_wrapper; }
#endif

    WEBKIT_SHARED_EXPORT void ref() const;
    WEBKIT_SHARED_EXPORT void deref() const;
#endif // DELEGATE_REF_COUNTING_TO_COCOA

    WEBKIT_SHARED_EXPORT static void* wrap(API::Object*);
    WEBKIT_SHARED_EXPORT static API::Object* unwrap(void*);

#if PLATFORM(COCOA) && defined(__OBJC__)
    WEBKIT_SHARED_EXPORT RetainPtr<NSObject<NSSecureCoding>> toNSObject();
    static RefPtr<API::Object> fromNSObject(id);

    static API::Object& fromWKObjectExtraSpace(id <WKObject>);
#endif

protected:
    WEBKIT_SHARED_EXPORT Object();

#if DELEGATE_REF_COUNTING_TO_COCOA
    // Each wrapper class is allocated by the directory that implements it.
    enum class WrapperOwner : uint8_t { Shared, UIProcess, WebProcess };
    static constexpr WrapperOwner wrapperOwner(Type);

    WEBKIT_SHARED_EXPORT static void* newObject(size_t, Type);
    static void* newUIProcessObject(size_t, Type);
    static void* newWebProcessObject(size_t, Type);

private:
#ifdef __OBJC__
    WEBKIT_SHARED_EXPORT static CFTypeRef allocateWrapper(Class);
    WEBKIT_SHARED_EXPORT static CFTypeRef allocateWKObject(Class, size_t);
#endif
    WEBKIT_SHARED_EXPORT static void* registerWrapperUnderConstruction(CFTypeRef);

    WEBKIT_SHARED_EXPORT static HashMap<Object*, CFTypeRef>& apiObjectsUnderConstruction();

    // Derived classes must override operator new and call the allocator that wrapperOwner() picks.
    void* operator new(size_t) = delete;

    const CFTypeRef m_wrapper;
#endif // DELEGATE_REF_COUNTING_TO_COCOA
#if ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS) && DELEGATE_REF_COUNTING_TO_COCOA
} SWIFT_SHARED_REFERENCE(.ref, .deref) SWIFT_RETURNED_AS_UNRETAINED_BY_DEFAULT;
#else
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refObject, derefObject);
#endif

#if DELEGATE_REF_COUNTING_TO_COCOA
constexpr Object::WrapperOwner Object::wrapperOwner(Type type)
{
    switch (type) {
#if ENABLE(APPLICATION_MANIFEST)
    case Type::ApplicationManifest:
#endif
#if ENABLE(ATTACHMENT_ELEMENT)
    case Type::Attachment:
#endif
    case Type::AuthenticationChallenge:
    case Type::AutomationSession:
    case Type::BackForwardList:
    case Type::BackForwardListItem:
    case Type::DebuggableInfo:
    case Type::Preferences:
    case Type::ProcessPool:
    case Type::ProcessPoolConfiguration:
    case Type::PageConfiguration:
    case Type::DataTask:
    case Type::Download:
    case Type::Feature:
    case Type::FrameInfo:
    case Type::FrameTreeNode:
#if PLATFORM(IOS_FAMILY)
    case Type::GeolocationPosition:
#endif
    case Type::HTTPCookieStore:
#if PLATFORM(MAC) || HAVE(UIKIT_WITH_MOUSE_SUPPORT)
    case Type::HitTestResult:
#endif
    case Type::Inspector:
    case Type::InspectorConfiguration:
#if ENABLE(INSPECTOR_EXTENSIONS)
    case Type::InspectorExtension:
#endif
    case Type::Navigation:
    case Type::NavigationAction:
    case Type::NavigationData:
    case Type::NavigationResponse:
    case Type::OpenPanelParameters:
    case Type::URLSchemeTask:
    case Type::UserContentController:
    case Type::ContentRuleList:
    case Type::ContentRuleListAction:
    case Type::ContentRuleListStore:
#if PLATFORM(IOS_FAMILY)
    case Type::ContextMenuElementInfo:
#endif
#if PLATFORM(MAC)
    case Type::ContextMenuElementInfoMac:
#endif
    case Type::CustomHeaderFields:
    case Type::ResourceLoadInfo:
    case Type::ResourceLoadStatisticsFirstParty:
    case Type::ResourceLoadStatisticsThirdParty:
    case Type::ContentWorld:
    case Type::ContentWorldConfiguration:
    case Type::TargetedElementInfo:
    case Type::TargetedElementRequest:
    case Type::TextRun:
    case Type::UserInitiatedAction:
    case Type::UserScript:
    case Type::UserStyleSheet:
    case Type::VisitedLinkStore:
#if ENABLE(WK_WEB_EXTENSIONS)
    case Type::WebExtension:
    case Type::WebExtensionContext:
    case Type::WebExtensionAction:
    case Type::WebExtensionCommand:
    case Type::WebExtensionController:
    case Type::WebExtensionControllerConfiguration:
    case Type::WebExtensionDataRecord:
    case Type::WebExtensionMatchPattern:
    case Type::WebExtensionMessagePort:
#if ENABLE(WK_WEB_EXTENSIONS_SIDEBAR)
    case Type::WebExtensionSidebar:
#endif
#endif
    case Type::WebPushDaemonConnection:
    case Type::WebPushMessage:
    case Type::WebPushSubscriptionData:
    case Type::WebsiteDataRecord:
    case Type::WebsiteDataStore:
    case Type::WebsiteDataStoreConfiguration:
    case Type::WebsitePolicies:
    case Type::WindowFeatures:
#if ENABLE(WEB_AUTHN)
    case Type::WebAuthenticationPanel:
    case Type::WebAuthenticationAssertionResponse:
#endif
    case Type::ScriptMessage:
    case Type::SerializedNode:
    case Type::JSHandle:
    case Type::FormInfo:
        return WrapperOwner::UIProcess;

    case Type::Bundle:
    case Type::BundlePage:
    case Type::BundleFrame:
    case Type::BundleHitTestResult:
    case Type::BundleCSSStyleDeclarationHandle:
    case Type::BundleNodeHandle:
    case Type::BundleRangeHandle:
    case Type::BundleScriptWorld:
        return WrapperOwner::WebProcess;

    default:
        return WrapperOwner::Shared;
    }
}
#endif // DELEGATE_REF_COUNTING_TO_COCOA

template <Object::Type ArgumentType>
class ObjectImpl : public Object {
public:
    static const Type APIType = ArgumentType;

protected:
    friend class Object;

    ObjectImpl() = default;

    Type type() const override { return APIType; }

#if DELEGATE_REF_COUNTING_TO_COCOA
    void* operator new(size_t size)
    {
        if constexpr (wrapperOwner(APIType) == WrapperOwner::UIProcess)
            return newUIProcessObject(size, APIType);
        else if constexpr (wrapperOwner(APIType) == WrapperOwner::WebProcess)
            return newWebProcessObject(size, APIType);
        else
            return newObject(size, APIType);
    }
    void* operator new(size_t, void* value) { return value; }
#endif
};

#if !DELEGATE_REF_COUNTING_TO_COCOA
inline void* Object::wrap(API::Object* object)
{
    return static_cast<void*>(object);
}

inline API::Object* Object::unwrap(void* object)
{
    return static_cast<API::Object*>(object);
}
#endif

using VectorRefPtrAPIObject = Vector<RefPtr<Object>>;
using RefPtrAPIObject = RefPtr<Object>;

} // namespace API

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refObject(API::Object* WTF_NONNULL obj)
{
    obj->ref();
}

inline void derefObject(API::Object* WTF_NONNULL obj)
{
    obj->deref();
}
#endif

#undef DELEGATE_REF_COUNTING_TO_COCOA

#define SPECIALIZE_TYPE_TRAITS_API_OBJECT(ClassName) \
SPECIALIZE_TYPE_TRAITS_BEGIN(API::ClassName) \
static bool isType(const API::Object& object) { return object.type() == API::Object::Type::ClassName; } \
SPECIALIZE_TYPE_TRAITS_END()
