/*
 *  Copyright (C) 1999-2001 Harri Porten (porten@kde.org)
 *  Copyright (C) 2003-2025 Apple Inc. All rights reserved.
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

#include "DOMWrapperWorld.h"
#include "WebCoreBuiltinNames.h"
#include "WebCoreJSBuiltins.h"
#include "WorkerThreadType.h"
#include <JavaScriptCore/WeakGCMap.h>
#include <wtf/AbstractRefCountedAndCanMakeWeakPtr.h>
#include <wtf/Function.h>
#include <wtf/HashSet.h>
#include <wtf/RefPtr.h>
#include <wtf/StdLibExtras.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakPtr.h>

namespace JSC {
class Exception;
}

namespace WebCore {

class ExtendedDOMClientIsoSubspaces;
class ExtendedDOMIsoSubspaces;
class GCDOMHeap;

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(JSHeapData);

class JSHeapData {
    WTF_MAKE_NONCOPYABLE(JSHeapData);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(JSHeapData, JSHeapData);
    friend class JSVMClientData;
public:
    JSHeapData(JSC::Heap&);
    ~JSHeapData();

    Lock& lock() LIFETIME_BOUND { return m_lock; }
    ExtendedDOMIsoSubspaces& subspaces() LIFETIME_BOUND { return m_subspaces; }
    GCDOMHeap& gcDOMHeap() LIFETIME_BOUND { return m_gcDOMHeap; }

    Vector<JSC::IsoSubspace*>& outputConstraintSpaces() LIFETIME_BOUND { return m_outputConstraintSpaces; }

    // Each entry pairs a subspace whose cell type declares reconcileWeakReferencesAtGCEnd() with a
    // functor that recovers that cell type, which only the code creating the subspace knows.
    using ReconcileWeakReferencesAtGCEndFunction = void (*)(JSC::HeapCell*, JSC::VM&, JSC::CollectionScope);
    Vector<std::pair<JSC::IsoSubspace*, ReconcileWeakReferencesAtGCEndFunction>>& weakReconciliationSpaces() LIFETIME_BOUND { return m_weakReconciliationSpaces; }

    void reconcileWeakReferencesAtGCEnd(JSC::VM&, JSC::CollectionScope);

    template<typename Func>
    void forEachOutputConstraintSpace(NOESCAPE const Func& func)
    {
        for (auto* space : m_outputConstraintSpaces)
            func(*space);
    }

private:
    Lock m_lock;

    JSC::IsoHeapCellType m_runtimeArrayHeapCellType;
#if PLATFORM(COCOA)
    JSC::IsoHeapCellType m_objcFallbackObjectImpHeapCellType;
#endif
    JSC::IsoHeapCellType m_observableArrayHeapCellType;
    JSC::IsoHeapCellType m_runtimeObjectHeapCellType;
    JSC::IsoHeapCellType m_windowProxyHeapCellType;
public:
    JSC::IsoHeapCellType m_heapCellTypeForJSDOMWindow;
    JSC::IsoHeapCellType m_heapCellTypeForJSDedicatedWorkerGlobalScope;
    JSC::IsoHeapCellType m_heapCellTypeForJSWorkerGlobalScope;
    JSC::IsoHeapCellType m_heapCellTypeForJSSharedWorkerGlobalScope;
    JSC::IsoHeapCellType m_heapCellTypeForJSServiceWorkerGlobalScope;
    JSC::IsoHeapCellType m_heapCellTypeForJSWorkletGlobalScope;
    JSC::IsoHeapCellType m_heapCellTypeForJSPaintWorkletGlobalScope;
#if ENABLE(WEB_AUDIO)
    JSC::IsoHeapCellType m_heapCellTypeForJSAudioWorkletGlobalScope;
#endif
    JSC::IsoHeapCellType m_heapCellTypeForJSIDBSerializationGlobalObject;

    // DOM exception wrappers (IDL [Exception] interfaces) are JSC::ErrorInstance subclasses, so
    // they need custom heap cell types.
    JSC::IsoHeapCellType m_heapCellTypeForJSDOMException;
    JSC::IsoHeapCellType m_heapCellTypeForJSQuotaExceededError;
#if ENABLE(WEB_RTC)
    JSC::IsoHeapCellType m_heapCellTypeForJSRTCError;
#endif
#if ENABLE(MEDIA_STREAM)
    JSC::IsoHeapCellType m_heapCellTypeForJSOverconstrainedError;
#endif
#if ENABLE(WEBGPU)
    JSC::IsoHeapCellType m_heapCellTypeForJSGPUPipelineError;
#endif
    JSC::IsoHeapCellType m_heapCellTypeForJSWebTransportError;
#if ENABLE(WEB_AUTHN)
    JSC::IsoHeapCellType m_heapCellTypeForJSWebAuthnOperationException;
#endif

private:
    JSC::IsoSubspace m_domBuiltinConstructorSpace;
    JSC::IsoSubspace m_domConstructorSpace;
    JSC::IsoSubspace m_domNamespaceObjectSpace;
    JSC::IsoSubspace m_domWindowPropertiesSpace;
    JSC::IsoSubspace m_runtimeArraySpace;
#if PLATFORM(COCOA)
    JSC::IsoSubspace m_objcFallbackObjectImpSpace;
#endif
    JSC::IsoSubspace m_observableArraySpace;
    JSC::IsoSubspace m_runtimeMethodSpace;
    JSC::IsoSubspace m_runtimeObjectSpace;
    JSC::IsoSubspace m_windowProxySpace;
    JSC::IsoSubspace m_idbSerializationSpace;

    const UniqueRef<ExtendedDOMIsoSubspaces> m_subspaces;
    const UniqueRef<GCDOMHeap> m_gcDOMHeap;
    Vector<JSC::IsoSubspace*> m_outputConstraintSpaces;
    Vector<std::pair<JSC::IsoSubspace*, ReconcileWeakReferencesAtGCEndFunction>> m_weakReconciliationSpaces;
};

DECLARE_ALLOCATOR_WITH_HEAP_IDENTIFIER(JSVMClientData);

class JSVMClientDataClient : public AbstractRefCountedAndCanMakeWeakPtr<JSVMClientDataClient> {
public:
    virtual ~JSVMClientDataClient() = default;
    virtual void willDestroyVM() = 0;
};

class JSVMClientData : public JSC::VM::ClientData {
    WTF_MAKE_NONCOPYABLE(JSVMClientData);
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED_WITH_HEAP_IDENTIFIER(JSVMClientData, JSVMClientData);
    friend class VMWorldIterator;

public:
    explicit JSVMClientData(JSC::VM&);

    virtual ~JSVMClientData();
    
    WEBCORE_EXPORT static void initNormalWorld(JSC::VM*, WorkerThreadType);

    DOMWrapperWorld& normalWorldSingleton() LIFETIME_BOUND { return *m_normalWorld; }

    void getAllWorlds(Vector<Ref<DOMWrapperWorld>>&);

    void rememberWorld(DOMWrapperWorld& world)
    {
        ASSERT(!m_worldSet.contains(&world));
        m_worldSet.add(&world);
    }

    void forgetWorld(DOMWrapperWorld& world)
    {
        ASSERT(m_worldSet.contains(&world));
        m_worldSet.remove(&world);
    }

    virtual String overrideSourceURL(const JSC::StackFrame&, const String& originalSourceURL) const;

    JSHeapData& heapData() LIFETIME_BOUND { return m_heapData.get(); }

    const WebCoreBuiltinNames& builtinNames() const { return WebCoreBuiltinNames::singleton(); }
    JSBuiltinFunctions& builtinFunctions() LIFETIME_BOUND { return m_builtinFunctions; }

    JSC::GCClient::IsoSubspace& domBuiltinConstructorSpace() LIFETIME_BOUND { return m_domBuiltinConstructorSpace; }
    JSC::GCClient::IsoSubspace& domConstructorSpace() LIFETIME_BOUND { return m_domConstructorSpace; }
    JSC::GCClient::IsoSubspace& domNamespaceObjectSpace() LIFETIME_BOUND { return m_domNamespaceObjectSpace; }
    JSC::GCClient::IsoSubspace& domWindowPropertiesSpace() LIFETIME_BOUND { return m_domWindowPropertiesSpace; }
    JSC::GCClient::IsoSubspace& runtimeArraySpace() LIFETIME_BOUND { return m_runtimeArraySpace; }
#if PLATFORM(COCOA)
    JSC::GCClient::IsoSubspace& objcFallbackObjectImpSpace() LIFETIME_BOUND { return m_objcFallbackObjectImpSpace; }
#endif
    JSC::GCClient::IsoSubspace& observableArraySpace() LIFETIME_BOUND { return m_observableArraySpace; }
    JSC::GCClient::IsoSubspace& runtimeMethodSpace() LIFETIME_BOUND { return m_runtimeMethodSpace; }
    JSC::GCClient::IsoSubspace& runtimeObjectSpace() LIFETIME_BOUND { return m_runtimeObjectSpace; }
    JSC::GCClient::IsoSubspace& windowProxySpace() LIFETIME_BOUND { return m_windowProxySpace; }
    JSC::GCClient::IsoSubspace& idbSerializationSpace() LIFETIME_BOUND { return m_idbSerializationSpace; }

    ExtendedDOMClientIsoSubspaces& clientSubspaces() LIFETIME_BOUND { return m_clientSubspaces; }

    JSC::WeakGCMap<JSHandleIdentifier, JSDOMGlobalObject>& jsHandleGlobalObjects() LIFETIME_BOUND { return m_jsHandleGlobalObjects; }

    void addClient(JSVMClientDataClient& client) { m_clients.add(client); }

private:
    bool isWebCoreJSClientData() const final { return true; }

    void reconcileWeakReferencesAtGCEnd(JSC::VM& vm, JSC::CollectionScope collectionScope) final
    {
        m_heapData->reconcileWeakReferencesAtGCEnd(vm, collectionScope);
    }

    HashSet<DOMWrapperWorld*> m_worldSet;
    RefPtr<DOMWrapperWorld> m_normalWorld;

    JSBuiltinFunctions m_builtinFunctions;

    // Declared before the client subspaces, which point into its subspaces, so that it outlives them.
    const UniqueRef<JSHeapData> m_heapData;
    JSC::GCClient::IsoSubspace m_domBuiltinConstructorSpace;
    JSC::GCClient::IsoSubspace m_domConstructorSpace;
    JSC::GCClient::IsoSubspace m_domNamespaceObjectSpace;
    JSC::GCClient::IsoSubspace m_domWindowPropertiesSpace;
    JSC::GCClient::IsoSubspace m_runtimeArraySpace;
#if PLATFORM(COCOA)
    JSC::GCClient::IsoSubspace m_objcFallbackObjectImpSpace;
#endif
    JSC::GCClient::IsoSubspace m_observableArraySpace;
    JSC::GCClient::IsoSubspace m_runtimeMethodSpace;
    JSC::GCClient::IsoSubspace m_runtimeObjectSpace;
    JSC::GCClient::IsoSubspace m_windowProxySpace;
    JSC::GCClient::IsoSubspace m_idbSerializationSpace;

    const UniqueRef<ExtendedDOMClientIsoSubspaces> m_clientSubspaces;

    JSC::WeakGCMap<JSHandleIdentifier, JSDOMGlobalObject> m_jsHandleGlobalObjects;

    WeakHashSet<JSVMClientDataClient> m_clients;
};

// Returns the first non-native source URL from the exception's stack frames without applying
// URL masking, unlike StackFrame::sourceURL(VM&) which goes through overrideSourceURL.
String unmaskedSourceURLFromException(JSC::Exception&, JSC::VM&);

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::JSVMClientData)
static bool isType(const JSC::VM::ClientData& clientData) { return clientData.isWebCoreJSClientData(); }
SPECIALIZE_TYPE_TRAITS_END()

namespace WebCore {

enum class UseCustomHeapCellType : bool { No, Yes };

template<typename T, UseCustomHeapCellType useCustomHeapCellType, typename GetClient, typename SetClient, typename GetServer, typename SetServer>
ALWAYS_INLINE JSC::GCClient::IsoSubspace* subspaceForImpl(JSC::VM& vm, ASCIILiteral name, GetClient getClient, SetClient setClient, GetServer getServer, SetServer setServer, JSC::HeapCellType& (*getCustomHeapCellType)(JSHeapData&) = nullptr)
{
    auto& clientData = *downcast<JSVMClientData>(vm.clientData);
    auto& clientSubspaces = clientData.clientSubspaces();
    if (auto* clientSpace = getClient(clientSubspaces))
        return clientSpace;

    auto& heapData = clientData.heapData();
    Locker locker { heapData.lock() };

    auto& subspaces = heapData.subspaces();
    JSC::IsoSubspace* space = getServer(subspaces);
    if (!space) {
        JSC::Heap& heap = vm.heap;
        std::unique_ptr<JSC::IsoSubspace> uniqueSubspace;
        static_assert(useCustomHeapCellType == UseCustomHeapCellType::Yes || std::is_base_of_v<JSC::JSDestructibleObject, T> || T::needsDestruction == JSC::DoesNotNeedDestruction);
        if constexpr (useCustomHeapCellType == UseCustomHeapCellType::Yes)
            uniqueSubspace = makeUnique<JSC::IsoSubspace> ISO_SUBSPACE_INIT_WITH_NAME(heap, getCustomHeapCellType(heapData), T, name);
        else {
            if constexpr (std::is_base_of_v<JSC::JSDestructibleObject, T>)
                uniqueSubspace = makeUnique<JSC::IsoSubspace> ISO_SUBSPACE_INIT_WITH_NAME(heap, heap.destructibleObjectHeapCellType, T, name);
            else
                uniqueSubspace = makeUnique<JSC::IsoSubspace> ISO_SUBSPACE_INIT_WITH_NAME(heap, heap.cellHeapCellType, T, name);
        }
        space = uniqueSubspace.get();
        setServer(subspaces, WTF::move(uniqueSubspace));

IGNORE_WARNINGS_BEGIN("unreachable-code")
IGNORE_WARNINGS_BEGIN("tautological-compare")
        void (*myVisitOutputConstraint)(JSC::JSCell*, JSC::SlotVisitor&) = T::visitOutputConstraints;
        void (*jsCellVisitOutputConstraint)(JSC::JSCell*, JSC::SlotVisitor&) = JSC::JSCell::visitOutputConstraints;
        if (myVisitOutputConstraint != jsCellVisitOutputConstraint)
            heapData.outputConstraintSpaces().append(space);
IGNORE_WARNINGS_END
IGNORE_WARNINGS_END

        if constexpr (requires (T* cell, JSC::VM& vm, JSC::CollectionScope collectionScope) { cell->reconcileWeakReferencesAtGCEnd(vm, collectionScope); }) {
            auto reconcileCell = [] (JSC::HeapCell* heapCell, JSC::VM& vm, JSC::CollectionScope collectionScope) {
                SUPPRESS_MEMORY_UNSAFE_CAST auto* cell = static_cast<T*>(heapCell);
                cell->reconcileWeakReferencesAtGCEnd(vm, collectionScope);
            };
            heapData.weakReconciliationSpaces().append({ space, reconcileCell });
        }
    }

    auto uniqueClientSubspace = makeUnique<JSC::GCClient::IsoSubspace>(*space);
    auto* clientSpace = uniqueClientSubspace.get();
    setClient(clientSubspaces, WTF::move(uniqueClientSubspace));
    return clientSpace;
}

ALWAYS_INLINE const WebCoreBuiltinNames& builtinNames(JSC::VM&)
{
    return WebCoreBuiltinNames::singleton();
}

} // namespace WebCore
