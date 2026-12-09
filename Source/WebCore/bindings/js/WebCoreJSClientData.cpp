/*
 * Copyright (C) 2017-2025 Apple Inc. All rights reserved.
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
#include "WebCoreJSClientData.h"

#include "DOMGCOutputConstraint.h"
#include "ElementInlines.h"
#include "ExtendedDOMClientIsoSubspaces.h"
#include "ExtendedDOMIsoSubspaces.h"
#include "GCDOMHeap.h"
#include "JSAudioWorkletGlobalScope.h"
#include "JSDOMBinding.h"
#include "JSDOMBuiltinConstructorBase.h"
#include "JSDOMException.h"
#include "JSDOMWindow.h"
#include "JSDOMWindowProperties.h"
#include "JSDedicatedWorkerGlobalScope.h"
#include "JSGPUPipelineError.h"
#include "JSIDBSerializationGlobalObject.h"
#include "JSObservableArray.h"
#include "JSPaintWorkletGlobalScope.h"
#include "JSQuotaExceededError.h"
#include "JSServiceWorkerGlobalScope.h"
#include "JSSharedWorkerGlobalScope.h"
#include "JSWebTransportError.h"
#include "JSWindowProxy.h"
#include "JSWorkerGlobalScope.h"
#include "JSWorkletGlobalScope.h"
#include <JavaScriptCore/CodeBlock.h>
#include <JavaScriptCore/FastMallocAlignedMemoryAllocator.h>
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/IdentifierInlines.h>
#include <JavaScriptCore/IsoHeapCellType.h>
#include <JavaScriptCore/JSDestructibleObjectHeapCellType.h>
#include <JavaScriptCore/MarkingConstraint.h>
#include <JavaScriptCore/SubspaceInlines.h>
#include <JavaScriptCore/VM.h>
#include <JavaScriptCore/WeakGCMapInlines.h>
#include "runtime_array.h"
#include "runtime_method.h"
#include "runtime_object.h"
#include <mutex>
#include <wtf/MainThread.h>

#if PLATFORM(COCOA)
#include "objc_runtime.h"
#endif

#if ENABLE(MEDIA_STREAM)
#include "JSOverconstrainedError.h"
#endif

#if ENABLE(WEB_AUTHN)
#include "JSWebAuthnOperationException.h"
#endif

#if ENABLE(WEB_RTC)
#include "JSRTCError.h"
#endif

namespace WebCore {
using namespace JSC;

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(JSHeapData);

JSHeapData::JSHeapData(Heap& heap)
    : m_runtimeArrayHeapCellType(JSC::IsoHeapCellType::Args<RuntimeArray>())
#if PLATFORM(COCOA)
    , m_objcFallbackObjectImpHeapCellType(JSC::IsoHeapCellType::Args<JSC::Bindings::ObjcFallbackObjectImp>())
#endif
    , m_observableArrayHeapCellType(JSC::IsoHeapCellType::Args<JSObservableArray>())
    , m_runtimeObjectHeapCellType(JSC::IsoHeapCellType::Args<JSC::Bindings::RuntimeObject>())
    , m_windowProxyHeapCellType(JSC::IsoHeapCellType::Args<JSWindowProxy>())
    , m_heapCellTypeForJSDOMWindow(JSC::IsoHeapCellType::Args<JSDOMWindow>())
    , m_heapCellTypeForJSDedicatedWorkerGlobalScope(JSC::IsoHeapCellType::Args<JSDedicatedWorkerGlobalScope>())
    , m_heapCellTypeForJSWorkerGlobalScope(JSC::IsoHeapCellType::Args<JSWorkerGlobalScope>())
    , m_heapCellTypeForJSSharedWorkerGlobalScope(JSC::IsoHeapCellType::Args<JSSharedWorkerGlobalScope>())
    , m_heapCellTypeForJSServiceWorkerGlobalScope(JSC::IsoHeapCellType::Args<JSServiceWorkerGlobalScope>())
    , m_heapCellTypeForJSWorkletGlobalScope(JSC::IsoHeapCellType::Args<JSWorkletGlobalScope>())
    , m_heapCellTypeForJSPaintWorkletGlobalScope(JSC::IsoHeapCellType::Args<JSPaintWorkletGlobalScope>())
#if ENABLE(WEB_AUDIO)
    , m_heapCellTypeForJSAudioWorkletGlobalScope(JSC::IsoHeapCellType::Args<JSAudioWorkletGlobalScope>())
#endif
    , m_heapCellTypeForJSIDBSerializationGlobalObject(JSC::IsoHeapCellType::Args<JSIDBSerializationGlobalObject>())
    , m_heapCellTypeForJSDOMException(JSC::IsoHeapCellType::Args<JSDOMException>())
    , m_heapCellTypeForJSQuotaExceededError(JSC::IsoHeapCellType::Args<JSQuotaExceededError>())
#if ENABLE(WEB_RTC)
    , m_heapCellTypeForJSRTCError(JSC::IsoHeapCellType::Args<JSRTCError>())
#endif
#if ENABLE(MEDIA_STREAM)
    , m_heapCellTypeForJSOverconstrainedError(JSC::IsoHeapCellType::Args<JSOverconstrainedError>())
#endif
    , m_heapCellTypeForJSGPUPipelineError(JSC::IsoHeapCellType::Args<JSGPUPipelineError>())
    , m_heapCellTypeForJSWebTransportError(JSC::IsoHeapCellType::Args<JSWebTransportError>())
#if ENABLE(WEB_AUTHN)
    , m_heapCellTypeForJSWebAuthnOperationException(JSC::IsoHeapCellType::Args<JSWebAuthnOperationException>())
#endif
    , m_domBuiltinConstructorSpace ISO_SUBSPACE_INIT(heap, heap.cellHeapCellType, JSDOMBuiltinConstructorBase)
    , m_domConstructorSpace ISO_SUBSPACE_INIT(heap, heap.cellHeapCellType, JSDOMConstructorBase)
    , m_domNamespaceObjectSpace ISO_SUBSPACE_INIT(heap, heap.cellHeapCellType, JSDOMObject)
    , m_domWindowPropertiesSpace ISO_SUBSPACE_INIT(heap, heap.cellHeapCellType, JSDOMWindowProperties)
    , m_runtimeArraySpace ISO_SUBSPACE_INIT(heap, m_runtimeArrayHeapCellType, RuntimeArray)
#if PLATFORM(COCOA)
    , m_objcFallbackObjectImpSpace ISO_SUBSPACE_INIT(heap, m_objcFallbackObjectImpHeapCellType, JSC::Bindings::ObjcFallbackObjectImp)
#endif
    , m_observableArraySpace ISO_SUBSPACE_INIT(heap, m_observableArrayHeapCellType, JSObservableArray)
    , m_runtimeMethodSpace ISO_SUBSPACE_INIT(heap, heap.cellHeapCellType, RuntimeMethod) // Hash:0xf70c4a85
    , m_runtimeObjectSpace ISO_SUBSPACE_INIT(heap, m_runtimeObjectHeapCellType, JSC::Bindings::RuntimeObject)
    , m_windowProxySpace ISO_SUBSPACE_INIT(heap, m_windowProxyHeapCellType, JSWindowProxy)
    , m_idbSerializationSpace ISO_SUBSPACE_INIT(heap, m_heapCellTypeForJSIDBSerializationGlobalObject, JSIDBSerializationGlobalObject)
    , m_subspaces(makeUniqueRef<ExtendedDOMIsoSubspaces>())
    , m_gcDOMHeap(makeUniqueRef<GCDOMHeap>(heap.vm()))
{
}

JSHeapData::~JSHeapData() = default;

void JSHeapData::reconcileWeakReferencesAtGCEnd(VM& vm, CollectionScope collectionScope)
{
    m_gcDOMHeap->reconcileAtGCEnd(collectionScope);

    for (auto& [space, reconcileCell] : m_weakReconciliationSpaces) {
        space->forEachMarkedCell(
            [&] (HeapCell* cell, HeapCell::Kind kind) {
                RELEASE_ASSERT(kind == HeapCell::Kind::JSCell);
                reconcileCell(cell, vm, collectionScope);
            });
    }
}

#define CLIENT_ISO_SUBSPACE_INIT(subspace) subspace(m_heapData->subspace)

DEFINE_ALLOCATOR_WITH_HEAP_IDENTIFIER(JSVMClientData);

// FIXME: Remove the __attribute__((nodebug)) when <rdar://68246686> is fixed.
#if COMPILER(CLANG)
__attribute__((nodebug))
#endif
WebCoreBuiltinNames::WebCoreBuiltinNames()
{
    m_privateNameSet.reserveInitialCapacity(1024);
    auto& jscBuiltinNames = JSC::BuiltinNames::singleton();
#define EXPORT_NAME(name) jscBuiltinNames.appendExternalName(m_privateNameSet, name##PublicName(), name##PrivateName());
    WEBCORE_COMMON_PRIVATE_IDENTIFIERS_EACH_PROPERTY_NAME(EXPORT_NAME)
#undef EXPORT_NAME
    JSBuiltinFunctions::exportNames(jscBuiltinNames, m_privateNameSet);
}

const WebCoreBuiltinNames& WebCoreBuiltinNames::singleton()
{
    static NeverDestroyed<WebCoreBuiltinNames> names;
    return names;
}

JSVMClientData::JSVMClientData(VM& vm)
    : m_builtinFunctions(vm)
    , m_heapData(makeUniqueRef<JSHeapData>(vm.heap))
    , CLIENT_ISO_SUBSPACE_INIT(m_domBuiltinConstructorSpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_domConstructorSpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_domNamespaceObjectSpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_domWindowPropertiesSpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_runtimeArraySpace)
#if PLATFORM(COCOA)
    , CLIENT_ISO_SUBSPACE_INIT(m_objcFallbackObjectImpSpace)
#endif
    , CLIENT_ISO_SUBSPACE_INIT(m_observableArraySpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_runtimeMethodSpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_runtimeObjectSpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_windowProxySpace)
    , CLIENT_ISO_SUBSPACE_INIT(m_idbSerializationSpace)
    , m_clientSubspaces(makeUniqueRef<ExtendedDOMClientIsoSubspaces>())
    , m_jsHandleGlobalObjects(vm)
{
    vm.setExternalPrivateNameSet(WebCoreBuiltinNames::singleton().privateNameSet());
}

#undef CLIENT_ISO_SUBSPACE_INIT

JSVMClientData::~JSVMClientData()
{
    // GC DOM objects destroyed by the heap's shutdown may have deferred derefs (D11), and the last
    // collections may have found objects with death callbacks dead (runAfterDeath).
    m_heapData->gcDOMHeap().moveDeathCallbacksOfDeadObjectsToDeferredWork();
    auto& vm = m_heapData->gcDOMHeap().vm();
    drainDeferredGCWork(vm);
    didDestroyVMForDeferredGCWork(vm);

    m_clients.forEach([](auto& client) {
        Ref { client }->willDestroyVM();
    });

    RELEASE_ASSERT(m_worldSet.contains(m_normalWorld.get()));
    RELEASE_ASSERT(m_worldSet.size() == 1);
    RELEASE_ASSERT(m_normalWorld->hasOneRef());
    m_normalWorld = nullptr;
    RELEASE_ASSERT(m_worldSet.isEmpty());
}

void JSVMClientData::getAllWorlds(Vector<Ref<DOMWrapperWorld>>& worlds)
{
    ASSERT(worlds.isEmpty());

    worlds.reserveInitialCapacity(m_worldSet.size());

    // It is necessary to order the `DOMWrapperWorld`s because certain callers expect the main world
    // to be the first item in the list, as they use the main world as an indicator of when the page
    // is ready to start evaluating JavaScript. For example, Web Inspector waits for the main world
    // change to clear any injected scripts and debugger/breakpoint state.

    auto& mainNormalWorld = mainThreadNormalWorldSingleton();

    // Add main normal world.
    if (m_worldSet.contains(&mainNormalWorld))
        worlds.append(mainNormalWorld);

    // Add other normal worlds.
    for (RefPtr world : m_worldSet) {
        if (world->type() != DOMWrapperWorld::Type::Normal)
            continue;
        if (world == &mainNormalWorld)
            continue;
        worlds.append(world.releaseNonNull());
    }

    // Add non-normal worlds.
    for (RefPtr world : m_worldSet) {
        if (world->type() == DOMWrapperWorld::Type::Normal)
            continue;
        worlds.append(world.releaseNonNull());
    }
}

void JSVMClientData::initNormalWorld(VM* vm, WorkerThreadType type)
{
    JSVMClientData* clientData = new JSVMClientData(*vm);
    vm->clientData = clientData; // ~VM deletes this pointer.

    vm->heap.addMarkingConstraint(makeUnique<DOMGCOutputConstraint>(*vm, clientData->heapData()));
    clientData->heapData().gcDOMHeap().registerConstraints();

    clientData->m_normalWorld = DOMWrapperWorld::create(*vm, DOMWrapperWorld::Type::Normal);
    vm->m_typedArrayController = adoptRef(new WebCoreTypedArrayController(type == WorkerThreadType::DedicatedWorker || type == WorkerThreadType::Worklet));
}

String unmaskedSourceURLFromException(JSC::Exception& exception, JSC::VM& vm)
{
    for (auto& frame : exception.stackForReporting(vm)) {
        String url = frame.sourceURL(vm, JSC::AllowURLOverride::No);
        if (!url.isEmpty() && url != "[native code]"_s)
            return url;
    }

    return emptyString();
}

String JSVMClientData::overrideSourceURL(const JSC::StackFrame& frame, const String& originalSourceURL) const
{
    if (originalSourceURL.isEmpty())
        return nullString();

    JSGlobalObject* globalObject = nullptr;
    if (auto* codeBlock = frame.codeBlock())
        globalObject = codeBlock->globalObject();
    else if (auto* callee = dynamicDowncast<JSObject>(frame.callee()))
        globalObject = callee->realm();
    RELEASE_ASSERT(globalObject);

    if (!globalObject->inherits<JSDOMWindowBase>())
        return nullString();

    GCKeepAlivePtr document = downcast<JSDOMWindowBase>(globalObject)->wrapped().documentIfLocal();
    if (!document)
        return nullString();

    return document->maskedURLForBindingsIfNeeded(URL(originalSourceURL)).string();
}

} // namespace WebCore

