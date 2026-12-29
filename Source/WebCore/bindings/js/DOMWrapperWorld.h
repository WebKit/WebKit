/*
 *  Copyright (C) 1999-2001 Harri Porten (porten@kde.org)
 *  Copyright (C) 2003, 2004, 2005, 2006, 2008, 2009 Apple Inc. All rights reserved.
 *  Copyright (C) 2007 Samuel Weinig <sam@webkit.org>
 *  Copyright (C) 2009 Google, Inc. All rights reserved.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#pragma once

#include <JavaScriptCore/ArrayBufferView.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakHashSet.h>

namespace JSC {
class JSArrayBufferView;
}

namespace WebCore {

class JSEventListener;
class WindowProxy;

typedef HashMap<void*, JSC::Weak<JSC::JSObject>> DOMObjectWrapperMap;

class DOMWrapperWorld : public RefCounted<DOMWrapperWorld>, public CanMakeSingleThreadWeakPtr<DOMWrapperWorld> {
public:
    enum class Type {
        Normal,   // Main (e.g. Page)
        User,     // User Scripts (e.g. Extensions)
        Internal, // WebKit Internal (e.g. Media Controls)
    };

    static Ref<DOMWrapperWorld> create(JSC::VM& vm, Type type = Type::Internal, const String& name = { })
    {
        return adoptRef(*new DOMWrapperWorld(vm, type, name));
    }
    WEBCORE_EXPORT ~DOMWrapperWorld();

    // Free as much memory held onto by this world as possible.
    WEBCORE_EXPORT void clearWrappers();

    // Called once the world's owner no longer uses it. A retired world never gets a new JSWindowProxy.
    WEBCORE_EXPORT void retire();
    bool isRetired() const { return m_isRetired; }

    void didCreateWindowProxy(WindowProxy* controller) { m_jsWindowProxies.add(controller); }
    void didDestroyWindowProxy(WindowProxy* controller) { m_jsWindowProxies.remove(controller); }

    void setAllowAutofill() { m_allowAutofill = true; }
    void clearAllowAutofillForTesting() { m_allowAutofill = false; }
    bool allowAutofill() const { return m_allowAutofill; }

    bool allowsJSHandleCreation() const { return m_allowsJSHandleCreation; }
    void setAllowsJSHandleCreation() { m_allowsJSHandleCreation = true; }

    void setAllowNodeSnapshotCreation() { m_allowNodeSnapshotCreation = true; }
    bool allowNodeSnapshotCreation() const { return m_allowNodeSnapshotCreation; }

    void setAllowElementUserInfo() { m_allowElementUserInfo = true; }
    bool allowElementUserInfo() const { return m_allowElementUserInfo; }

    void setShadowRootIsAlwaysOpen() { m_shadowRootIsAlwaysOpen = true; }
    bool shadowRootIsAlwaysOpen() const { return m_shadowRootIsAlwaysOpen; }

    void setClosedShadowRootIsExposedForExtensions() { m_closedShadowRootIsExposedForExtensions = true; }
    bool closedShadowRootIsExposedForExtensions() const { return m_closedShadowRootIsExposedForExtensions; }

    void disableLegacyOverrideBuiltInsBehavior() { m_shouldDisableLegacyOverrideBuiltInsBehavior = true; }
    bool shouldDisableLegacyOverrideBuiltInsBehavior() const { return m_shouldDisableLegacyOverrideBuiltInsBehavior; }

    void setAllowPostLegacySynchronousMessage() { m_allowPostLegacySynchronousMessage = true; }
    bool allowPostLegacySynchronousMessage() const { return m_allowPostLegacySynchronousMessage; }

    void setIsMediaControls() { m_isMediaControls = true; }
    bool isMediaControls() const { return m_isMediaControls; }

    DOMObjectWrapperMap& wrappers() LIFETIME_BOUND { return m_wrappers; }

    Type type() const { return m_type; }
    bool isNormal() const { return m_type == Type::Normal; }
    bool isNonNormal() const { return m_type != Type::Normal; }
    bool isUser() const { return m_type == Type::User; }

    const String& name() const LIFETIME_BOUND { return m_name; }

    JSC::VM& vm() const { return m_vm; }

    void addEventListener(JSEventListener&);
    void removeEventListener(JSEventListener&);

    JSC::JSArrayBufferView* arrayBufferViewWrapper(JSC::ArrayBufferView&) const;
    void cacheArrayBufferViewWrapper(JSC::ArrayBufferView&, JSC::JSArrayBufferView&);

protected:
    DOMWrapperWorld(JSC::VM&, Type, const String& name);

private:
    struct ArrayBufferViewWrapper;
    class ArrayBufferViewWrapperOwner;

    // Delete out of line so code that sees only the forward declaration, such as Swift's C++ importer, can destroy the map.
    struct ArrayBufferViewWrapperDeleter {
        void operator()(ArrayBufferViewWrapper*) const;
    };

    JSC::VM& m_vm;
    HashSet<WindowProxy*> m_jsWindowProxies;
    DOMObjectWrapperMap m_wrappers;
    HashMap<void*, std::unique_ptr<ArrayBufferViewWrapper, ArrayBufferViewWrapperDeleter>> m_arrayBufferViewWrappers;

    WeakHashSet<JSEventListener> m_eventListeners;

    String m_name;
    Type m_type { Type::Internal };

    bool m_allowAutofill : 1 { false };
    bool m_allowElementUserInfo : 1 { false };
    bool m_shadowRootIsAlwaysOpen : 1 { false };
    bool m_closedShadowRootIsExposedForExtensions : 1 { false };
    bool m_shouldDisableLegacyOverrideBuiltInsBehavior : 1 { false };
    bool m_allowsJSHandleCreation : 1 { false };
    bool m_allowNodeSnapshotCreation : 1 { false };
    bool m_allowPostLegacySynchronousMessage : 1 { false };
    bool m_isMediaControls : 1 { false };
    bool m_isRetired : 1 { false };
};

// The wrapper is not what keeps the view alive, so the view's address, which is its key, could be reused
// for another view while the wrapper is alive. Keeping a reference to the view prevents that.
struct DOMWrapperWorld::ArrayBufferViewWrapper {
    WTF_MAKE_STRUCT_TZONE_ALLOCATED(ArrayBufferViewWrapper);

    ArrayBufferViewWrapper(DOMWrapperWorld& world, JSC::ArrayBufferView& view)
        : world(world)
        , view(view)
    {
    }

    SingleThreadWeakPtr<DOMWrapperWorld> world;
    const Ref<JSC::ArrayBufferView> view;
    JSC::Weak<JSC::JSArrayBufferView> wrapper;
};

NODELETE DOMWrapperWorld& normalWorld(JSC::VM&);
WEBCORE_EXPORT DOMWrapperWorld& mainThreadNormalWorldSingleton();

inline DOMWrapperWorld& debuggerWorldSingleton() { return mainThreadNormalWorldSingleton(); }
inline DOMWrapperWorld& pluginWorldSingleton() { return mainThreadNormalWorldSingleton(); }

DOMWrapperWorld& currentWorld(JSC::JSGlobalObject&);
DOMWrapperWorld& worldForDOMObject(JSC::JSObject&);

inline DOMWrapperWorld& currentWorld(JSC::JSGlobalObject& lexicalGlobalObject)
{
    return uncheckedDowncast<JSDOMGlobalObject>(&lexicalGlobalObject)->world();
}

inline DOMWrapperWorld& worldForDOMObject(JSC::JSObject& object)
{
    return uncheckedDowncast<JSDOMGlobalObject>(object.realm())->world();
}

} // namespace WebCore
