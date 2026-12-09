/*
 * Copyright (C) 2011, 2015 Google Inc. All rights reserved.
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "WebCoreTestSupport.h"

#include "AXIsolatedTree.h"
#include "AXTreeStore.h"
#include "CommonVM.h"
#include "DeprecatedGlobalSettings.h"
#include "DocumentFragment.h"
#include "DocumentPage.h"
#include "FrameDestructionObserverInlines.h"
#include "GCDOMHeap.h"
#include "InternalSettings.h"
#include "Internals.h"
#include "JSDocument.h"
#include "JSInternals.h"
#include "JSServiceWorkerInternals.h"
#include "JSWorkerGlobalScope.h"
#include "JSWorkerInternals.h"
#include "LocalFrame.h"
#include "LogInitialization.h"
#include "Logging.h"
#include "MockGamepadProvider.h"
#include "ProcessWarming.h"
#include "SWContextManager.h"
#include "ServiceWorkerGlobalScope.h"
#include "SincResampler.h"
#include "WheelEventTestMonitor.h"
#include "WorkerGlobalScope.h"
#include "WorkerInternals.h"
#include "WorkerThread.h"
#include "XMLDocument.h"
#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/HeapProfiler.h>
#include <JavaScriptCore/HeapSnapshotBuilder.h>
#include <JavaScriptCore/CallFrame.h>
#include <JavaScriptCore/IdentifierInlines.h>
#include <JavaScriptCore/JITOperationList.h>
#include <JavaScriptCore/JSObjectRef.h>
#include <JavaScriptCore/JSValueRef.h>
#include <JavaScriptCore/TopExceptionScope.h>
#include <JavaScriptCore/HeapCellInlines.h>
#include <dlfcn.h>
#include <wtf/Deque.h>
#include <wtf/StackPointer.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/JSONValues.h>
#include <wtf/URLParser.h>
#include <wtf/text/MakeString.h>

#if PLATFORM(COCOA)
#include "UTIRegistry.h"
#include <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#endif

#if HAVE(TEXT_SCALE_FACTOR)
#include "FontCacheCoreText.h"
#endif

namespace WebCoreTestSupport {
using namespace JSC;
using namespace WebCore;

void initializeNames()
{
    ProcessWarming::initializeNames();
}

void injectInternalsObject(JSContextRef context)
{
    JSGlobalObject* lexicalGlobalObject = toJS(context);
    VM& vm = lexicalGlobalObject->vm();
    auto scope = DECLARE_TOP_EXCEPTION_SCOPE(vm);
    JSLockHolder lock(vm);
    JSDOMGlobalObject* globalObject = downcast<JSDOMGlobalObject>(lexicalGlobalObject);
    if (RefPtr document = dynamicDowncast<Document>(*globalObject->scriptExecutionContext())) {
        globalObject->putDirect(vm, Identifier::fromString(vm, Internals::internalsId), toJS(lexicalGlobalObject, globalObject, Internals::create(*document)));
        Options::useDollarVM() = true;
        globalObject->exposeDollarVM(vm);
    }
    EXCEPTION_ASSERT_UNUSED(scope, !scope.exception());
}

void resetInternalsObject(JSContextRef context)
{
    JSGlobalObject* lexicalGlobalObject = toJS(context);
    JSLockHolder lock(lexicalGlobalObject);
    JSDOMGlobalObject* globalObject = downcast<JSDOMGlobalObject>(lexicalGlobalObject);
    Ref document = downcast<Document>(*globalObject->scriptExecutionContext());
    RefPtr page = document->page();
    RELEASE_ASSERT_WITH_MESSAGE(page, "Frame or Page is nullptr when Document is in a bad state");
    Internals::resetToConsistentState(*page);
    protect(InternalSettings::from(page.get()))->resetToConsistentState();
}

void monitorWheelEvents(WebCore::LocalFrame& frame, bool clearLatchingState)
{
    RefPtr page = frame.page();
    if (!page)
        return;

    page->startMonitoringWheelEvents(clearLatchingState);
}

void setWheelEventMonitorTestCallbackAndStartMonitoring(bool expectWheelEndOrCancel, bool expectMomentumEnd, WebCore::LocalFrame& frame, JSContextRef context, JSObjectRef jsCallbackFunction)
{
    RefPtr page = frame.page();
    if (!page || !page->isMonitoringWheelEvents())
        return;

    JSValueProtect(context, jsCallbackFunction);

    if (auto wheelEventTestMonitor = page->wheelEventTestMonitor()) {
        wheelEventTestMonitor->setTestCallbackAndStartMonitoring(expectWheelEndOrCancel, expectMomentumEnd, [=](void) {
            JSObjectCallAsFunction(context, jsCallbackFunction, nullptr, 0, nullptr, nullptr);
            JSValueUnprotect(context, jsCallbackFunction);
        });
    }
}

void clearWheelEventTestMonitor(WebCore::LocalFrame& frame)
{
    RefPtr page = frame.page();
    if (!page)
        return;

    page->clearWheelEventTestMonitor();
}

void setLogChannelToAccumulate(const String& name)
{
#if !LOG_DISABLED
    logChannels().setLogChannelToAccumulate(name);
#else
    UNUSED_PARAM(name);
#endif
}

void clearAllLogChannelsToAccumulate()
{
#if !LOG_DISABLED
    logChannels().clearAllLogChannelsToAccumulate();
#endif
}

void initializeLogChannelsIfNecessary()
{
#if !LOG_DISABLED || !RELEASE_LOG_DISABLED
    logChannels().initializeLogChannelsIfNecessary();
#endif
}

void setAllowsAnySSLCertificate(bool allowAnySSLCertificate)
{
    DeprecatedGlobalSettings::setAllowsAnySSLCertificate(allowAnySSLCertificate);
}

bool allowsAnySSLCertificate()
{
    return DeprecatedGlobalSettings::allowsAnySSLCertificate();
}

void setLinkedOnOrAfterEverythingForTesting()
{
#if PLATFORM(COCOA)
    enableAllSDKAlignedBehaviors();
#endif
}

#if ENABLE(ACCESSIBILITY_ISOLATED_TREE)
void setAccessibilityIsolatedTreeEnabled(bool isEnabled)
{
    DeprecatedGlobalSettings::setIsAccessibilityIsolatedTreeEnabled(isEnabled);
}

bool isAccessibilityIsolatedTreeModeEnabled()
{
    return AXObjectCache::isIsolatedTreeEnabled();
}

NODELETE static Function<void()>& accessibilityTestTeardownCallback()
{
    static NeverDestroyed<Function<void()>> callback;
    return callback.get();
}

void setAccessibilityTestTeardownCallback(Function<void()>&& callback)
{
    accessibilityTestTeardownCallback() = WTF::move(callback);
}

void notifyAccessibilityTestTeardown()
{
    if (auto& callback = accessibilityTestTeardownCallback())
        callback();
}
#endif

void installMockGamepadProvider()
{
#if ENABLE(GAMEPAD)
    GamepadProvider::setSharedProvider(MockGamepadProvider::singleton());
#endif
}

void connectMockGamepad(unsigned gamepadIndex)
{
#if ENABLE(GAMEPAD)
    MockGamepadProvider::singleton().connectMockGamepad(gamepadIndex);
#else
    UNUSED_PARAM(gamepadIndex);
#endif
}

void disconnectMockGamepad(unsigned gamepadIndex)
{
#if ENABLE(GAMEPAD)
    MockGamepadProvider::singleton().disconnectMockGamepad(gamepadIndex);
#else
    UNUSED_PARAM(gamepadIndex);
#endif
}

void setMockGamepadDetails(unsigned gamepadIndex, const String& gamepadID, const String& mapping, unsigned axisCount, unsigned buttonCount, bool supportsDualRumble, bool wasConnected)
{
#if ENABLE(GAMEPAD)
    MockGamepadProvider::singleton().setMockGamepadDetails(gamepadIndex, gamepadID, mapping, axisCount, buttonCount, supportsDualRumble, wasConnected);
#else
    UNUSED_PARAM(gamepadIndex);
    UNUSED_PARAM(gamepadID);
    UNUSED_PARAM(mapping);
    UNUSED_PARAM(axisCount);
    UNUSED_PARAM(buttonCount);
    UNUSED_PARAM(supportsDualRumble);
    UNUSED_PARAM(wasConnected);
#endif
}

void setMockGamepadAxisValue(unsigned gamepadIndex, unsigned axisIndex, double axisValue)
{
#if ENABLE(GAMEPAD)
    MockGamepadProvider::singleton().setMockGamepadAxisValue(gamepadIndex, axisIndex, axisValue);
#else
    UNUSED_PARAM(gamepadIndex);
    UNUSED_PARAM(axisIndex);
    UNUSED_PARAM(axisValue);
#endif
}

void setMockGamepadButtonValue(unsigned gamepadIndex, unsigned buttonIndex, double buttonValue)
{
#if ENABLE(GAMEPAD)
    MockGamepadProvider::singleton().setMockGamepadButtonValue(gamepadIndex, buttonIndex, buttonValue);
#else
    UNUSED_PARAM(gamepadIndex);
    UNUSED_PARAM(buttonIndex);
    UNUSED_PARAM(buttonValue);
#endif
}

void setupNewlyCreatedServiceWorker(uint64_t serviceWorkerIdentifier)
{
    auto identifier = AtomicObjectIdentifier<ServiceWorkerIdentifierType>(serviceWorkerIdentifier);
    SWContextManager::singleton().postTaskToServiceWorker(identifier, [identifier] (ServiceWorkerGlobalScope& globalScope) {
        CheckedPtr script = globalScope.script();
        if (!script)
            return;

        auto& globalObject = *globalScope.globalObject();
        auto& vm = globalObject.vm();
        JSLockHolder locker(vm);
        auto* contextWrapper = script->globalScopeWrapper();
        contextWrapper->putDirect(vm, Identifier::fromString(vm, Internals::internalsId), toJS(&globalObject, contextWrapper, ServiceWorkerInternals::create(globalScope, identifier)));
    });
}

void setupWorkerInternals()
{
    WorkerThread::setGlobalScopeCreatedCallbackForTesting([](WorkerGlobalScope& globalScope) {
        // Service workers get ServiceWorkerInternals from setupNewlyCreatedServiceWorker().
        if (is<ServiceWorkerGlobalScope>(globalScope))
            return;

        CheckedPtr script = globalScope.script();
        if (!script)
            return;

        auto& globalObject = *globalScope.globalObject();
        auto& vm = globalObject.vm();
        JSLockHolder locker(vm);
        auto* contextWrapper = script->globalScopeWrapper();
        contextWrapper->putDirect(vm, Identifier::fromString(vm, Internals::internalsId), toJS(&globalObject, contextWrapper, WorkerInternals::create()));
    });
}

#if PLATFORM(COCOA)
void setAdditionalSupportedImageTypesForTesting(const String& imageTypes)
{
    WebCore::setAdditionalSupportedImageTypesForTesting(imageTypes);
}
#endif

#if ENABLE(JIT_OPERATION_VALIDATION) || ENABLE(JIT_OPERATION_DISASSEMBLY)

extern const JSC::JITOperationAnnotation startOfJITOperationsInWebCoreTestSupport __asm__("section$start$__DATA_CONST$__jsc_ops");
extern const JSC::JITOperationAnnotation endOfJITOperationsInWebCoreTestSupport __asm__("section$end$__DATA_CONST$__jsc_ops");

#if ENABLE(JIT_OPERATION_VALIDATION)

void populateJITOperations()
{
    static std::once_flag onceKey;
    std::call_once(onceKey, [] {
        JSC::JITOperationList::populatePointersInEmbedder(&startOfJITOperationsInWebCoreTestSupport, &endOfJITOperationsInWebCoreTestSupport);
    });
#if ENABLE(JIT_OPERATION_DISASSEMBLY)
    if (JSC::Options::needDisassemblySupport()) [[unlikely]]
        populateDisassemblyLabels();
#endif
}
#endif // ENABLE(JIT_OPERATION_VALIDATION)

#if ENABLE(JIT_OPERATION_DISASSEMBLY)
void populateDisassemblyLabels()
{
    static std::once_flag onceKey;
    std::call_once(onceKey, [] {
        JSC::JITOperationList::populateDisassemblyLabelsInEmbedder(&startOfJITOperationsInWebCoreTestSupport, &endOfJITOperationsInWebCoreTestSupport);
    });
}
#endif // ENABLE(JIT_OPERATION_DISASSEMBLY)

#endif // ENABLE(JIT_OPERATION_VALIDATION) || ENABLE(JIT_OPERATION_DISASSEMBLY)

#if HAVE(TEXT_SCALE_FACTOR)
double textScaleFactorForContentSizeCategory(const String& contentSizeCategory)
{
    return WebCore::textScaleFactorForContentSizeCategory(contentSizeCategory.createCFString());
}
#endif

#if ENABLE(WEB_AUDIO)
void testSincResamplerProcessBuffer(std::span<const float> source, std::span<float> destination, double scaleFactor)
{
    SincResampler::processBuffer(source, destination, scaleFactor);
}
#endif // ENABLE(WEB_AUDIO)

bool testDocumentFragmentParseXML(const String& chunk, OptionSet<ParserContentPolicy> parserContentPolicy)
{
    ProcessWarming::prewarmGlobally();

    auto settings = Settings::create(nullptr);
    Ref document = WebCore::XMLDocument::createXHTML(nullptr, settings, URL());
    Ref fragment = document->createDocumentFragment();

    return fragment->parseXML(chunk, nullptr, parserContentPolicy);
}

// For the leak paths below: the slots of this thread's stack that point into `cell` (the conservative roots a heap
// snapshot does not record), each with the function whose frame holds it (frame-pointer walk, dladdr symbols).
WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN
NEVER_INLINE static String describeStackSlotsPointingInto(uintptr_t cell)
{
    size_t size = std::bit_cast<JSC::HeapCell*>(cell)->cellSize();
    auto* origin = static_cast<uintptr_t*>(Thread::currentSingleton().stack().origin());
    Vector<std::pair<uintptr_t*, void*>> frames; // Frame record, return address into its caller.
    for (auto* fp = static_cast<uintptr_t*>(__builtin_frame_address(0)); fp && fp < origin && frames.size() < 500; ) {
        frames.append({ fp, std::bit_cast<void*>(fp[1]) });
        auto* next = std::bit_cast<uintptr_t*>(fp[0]);
        if (next <= fp)
            break;
        fp = next;
    }
    auto symbol = [](void* address) -> String {
        Dl_info info;
        if (!address || !dladdr(WTF::untagCodePtr<void*, CFunctionPtrTag>(address), &info) || !info.dli_sname)
            return makeString("0x"_s, hex(std::bit_cast<uintptr_t>(address), Lowercase));
        return String::fromUTF8(info.dli_sname);
    };
    StringBuilder builder;
    unsigned count = 0;
    // Start above the leak dump's own frames (this function and dumpGCDOMRetainingPathsOfFramelessDocumentsIfRequested()).
    auto* firstSlot = frames.size() > 2 ? frames[2].first : static_cast<uintptr_t*>(currentStackPointer());
    for (auto* slot = firstSlot; slot < origin && count < 8; ++slot) {
        if (*slot < cell || *slot >= cell + size)
            continue;
        ++count;
        String owner = "a frame above the frame-pointer chain"_s;
        for (size_t k = 1; k < frames.size(); ++k) {
            if (frames[k].first > slot) {
                owner = symbol(frames[k - 1].second);
                break;
            }
        }
        builder.append("      on this thread's stack at origin-"_s, (origin - slot) * sizeof(uintptr_t), " (+"_s, *slot - cell, "), in "_s, owner, '\n');
    }
    if (!count)
        builder.append("      not on this thread's stack\n"_s);
    else {
        // Which frames hold those slots: the frame-pointer chain from here to the stack origin.
        builder.append("      frames (origin-offset of each frame record, function):"_s);
        for (size_t k = 1; k < frames.size(); ++k)
            builder.append(' ', (origin - frames[k].first) * sizeof(uintptr_t), ':', symbol(frames[k - 1].second).left(60));
        builder.append('\n');
    }

#if CPU(ARM64) && OS(DARWIN)
    // The other threads the heap scans conservatively (those that took commonVM()'s lock): their registers and stacks.
    // Nothing may allocate while a thread is suspended, so the hits go into a buffer reserved up front.
    struct Hit { uint32_t thread; bool isRegister; size_t offset; };
    Vector<Hit> hits;
    hits.reserveInitialCapacity(32);
    unsigned otherThreads = 0;
    {
        auto& machineThreads = commonVM().heap.machineThreads();
        Locker locker { machineThreads.getLock() };
        ThreadSuspendLocker suspendLocker;
        for (auto& thread : machineThreads.threads(locker)) {
            if (thread.ptr() == &Thread::currentSingleton())
                continue;
            ++otherThreads;
            if (!thread->suspend(suspendLocker))
                continue;
            PlatformRegisters registers;
            size_t registersSize = thread->getRegisters(suspendLocker, registers);
            auto* words = reinterpret_cast<uintptr_t*>(&registers);
            for (size_t i = 0; i < registersSize / sizeof(uintptr_t) && hits.size() < hits.capacity(); ++i) {
                if (words[i] >= cell && words[i] < cell + size)
                    hits.append({ thread->uid(), true, i });
            }
            auto* threadOrigin = static_cast<uintptr_t*>(thread->stack().origin());
            for (auto* slot = std::bit_cast<uintptr_t*>(arm_thread_state64_get_sp(registers)); slot && slot < threadOrigin && hits.size() < hits.capacity(); ++slot) {
                if (*slot >= cell && *slot < cell + size)
                    hits.append({ thread->uid(), false, static_cast<size_t>(threadOrigin - slot) * sizeof(uintptr_t) });
            }
            thread->resume(suspendLocker);
        }
    }
    for (auto& hit : hits)
        builder.append("      on thread "_s, hit.thread, hit.isRegister ? "'s register word "_s : "'s stack at origin-"_s, hit.offset, '\n');
    if (!hits.size())
        builder.append("      not on the other "_s, otherThreads, " threads the heap scans\n"_s);
#endif
    return builder.toString();
}
// For a document whose paths found only conditional roots (an opaque root of the document's tree or window made them
// reachable, so something else marked the tree first): the slots of this thread's stack that point into any cell from
// which the document is reachable. A stale pointer to a cell that other cells also reference is not a "no recorded
// root" node, so the search above does not see it.
NEVER_INLINE static String describeStackSlotsPointingIntoAny(Vector<std::pair<uintptr_t, unsigned>>&& cells, const Vector<String>& descriptions)
{
    std::ranges::sort(cells);
    Vector<uintptr_t> ends;
    for (auto& [cell, index] : cells)
        ends.append(cell + std::bit_cast<JSC::HeapCell*>(cell)->cellSize());
    auto* origin = static_cast<uintptr_t*>(Thread::currentSingleton().stack().origin());
    Vector<std::pair<uintptr_t*, void*>> frames;
    for (auto* fp = static_cast<uintptr_t*>(__builtin_frame_address(0)); fp && fp < origin && frames.size() < 500; ) {
        frames.append({ fp, std::bit_cast<void*>(fp[1]) });
        auto* next = std::bit_cast<uintptr_t*>(fp[0]);
        if (next <= fp)
            break;
        fp = next;
    }
    StringBuilder builder;
    unsigned count = 0;
    auto* firstSlot = frames.size() > 2 ? frames[2].first : static_cast<uintptr_t*>(currentStackPointer());
    for (auto* slot = firstSlot; slot < origin && count < 10; ++slot) {
        auto value = *slot;
        auto it = std::upper_bound(cells.begin(), cells.end(), std::pair<uintptr_t, unsigned> { value, std::numeric_limits<unsigned>::max() });
        if (it == cells.begin())
            continue;
        size_t k = it - cells.begin() - 1;
        if (value >= ends[k])
            continue;
        ++count;
        String owner = "a frame above the frame-pointer chain"_s;
        for (size_t f = 1; f < frames.size(); ++f) {
            if (frames[f].first > slot) {
                Dl_info info;
                void* address = WTF::untagCodePtr<void*, CFunctionPtrTag>(frames[f - 1].second);
                owner = address && dladdr(address, &info) && info.dli_sname ? String::fromUTF8(info.dli_sname) : "?"_s;
                break;
            }
        }
        builder.append("    STACK origin-"_s, (origin - slot) * sizeof(uintptr_t), " in "_s, owner.left(80), " -> "_s, descriptions[cells[k].second].left(120), " (+"_s, value - cells[k].first, ")\n"_s);
    }
    if (!count)
        builder.append("    no slot of this thread's stack points into a cell the document is reachable from\n"_s);
    return builder.toString();
}
WTF_ALLOW_UNSAFE_BUFFER_USAGE_END

void dumpGCDOMRetainingPathsOfFramelessDocumentsIfRequested(const String& label)
{
    static const char* outputPath = getenv("WEBKIT_GC_DOM_LEAK_PATHS");
    if (!outputPath)
        return;

    auto& vm = commonVM();
    JSLockHolder lock(vm);

    // Addresses only: a Ref here would be a pin, and the pin a root of the snapshot.
    HashMap<String, String> targets; // cell address as the snapshot prints it -> document URL
    for (auto& document : Document::allDocuments()) {
        if (document->frame())
            continue;
        auto address = makeString("0x"_s, hex(reinterpret_cast<uintptr_t>(gcCell(document.get())), Lowercase));
        targets.add(address, document->url().string());
    }
    if (targets.isEmpty())
        return;

    String json;
    {
        sanitizeStackForVM(vm);
        DeferGCForAWhile deferGC(vm);
        HeapSnapshotBuilder builder(vm.ensureHeapProfiler(), HeapSnapshotBuilder::SnapshotType::GCDebuggingSnapshot);
        builder.buildSnapshot();
        json = builder.json();
    }
    auto value = JSON::Value::parseJSON(json);
    json = { };
    if (!value || !value->asObject())
        return;
    auto snapshot = value->asObject();
    auto nodes = snapshot->getArray("nodes"_s);
    auto classNames = snapshot->getArray("nodeClassNames"_s);
    auto edges = snapshot->getArray("edges"_s);
    auto edgeTypes = snapshot->getArray("edgeTypes"_s);
    auto edgeNames = snapshot->getArray("edgeNames"_s);
    auto roots = snapshot->getArray("roots"_s);
    auto labels = snapshot->getArray("labels"_s);
    if (!nodes || !classNames || !edges || !edgeTypes || !edgeNames || !roots || !labels)
        return;

    auto integerAt = [](JSON::Array& array, size_t index) { return array.get(index)->asInteger().value_or(0); };
    auto stringAt = [](JSON::Array& array, size_t index) { return index < array.length() ? array.get(index)->asString() : String(); };

    constexpr size_t nodeFields = 7;
    size_t nodeCount = nodes->length() / nodeFields;
    HashMap<int, unsigned> idToIndex;
    Vector<String> descriptions(nodeCount);
    Vector<uintptr_t> addresses(nodeCount);
    HashMap<String, unsigned> addressToIndex;
    HashMap<String, String> pinned;
    for (auto& entry : gcDOMHeap(vm).pinnedCellsForTesting())
        pinned.set(makeString("0x"_s, hex(reinterpret_cast<uintptr_t>(std::get<0>(entry)), Lowercase)), makeString(std::get<1>(entry), " pins="_s, std::get<2>(entry)));
    for (size_t i = 0; i < nodeCount; ++i) {
        idToIndex.set(integerAt(*nodes, i * nodeFields) + 1, i);
        auto address = stringAt(*nodes, i * nodeFields + 5);
        addressToIndex.set(address, i);
        addresses[i] = address.startsWith("0x"_s) ? parseInteger<uint64_t>(StringView(address).substring(2), 16).value_or(0) : 0;
        auto nodeLabel = stringAt(*labels, integerAt(*nodes, i * nodeFields + 4));
        StringBuilder builder;
        builder.append(stringAt(*classNames, integerAt(*nodes, i * nodeFields + 2)), '@', address);
        if (!nodeLabel.isEmpty())
            builder.append(" '"_s, nodeLabel.left(80), '\'');
        auto pin = pinned.find(address);
        if (pin != pinned.end())
            builder.append(" [PINNED "_s, pin->value, ']');
        descriptions[i] = builder.toString();
    }
    Vector<Vector<std::pair<unsigned, String>>> incoming(nodeCount);
    for (size_t e = 0; e + 3 < edges->length(); e += 4) {
        auto from = idToIndex.find(integerAt(*edges, e) + 1);
        auto to = idToIndex.find(integerAt(*edges, e + 1) + 1);
        if (from == idToIndex.end() || to == idToIndex.end())
            continue;
        auto type = stringAt(*edgeTypes, integerAt(*edges, e + 2));
        auto extra = integerAt(*edges, e + 3);
        String name;
        if (type == "Property"_s || type == "Variable"_s)
            name = stringAt(*edgeNames, extra);
        else if (type == "Index"_s)
            name = makeString('[', extra, ']');
        incoming[to->value].append({ from->value, name.isEmpty() ? type : makeString(type, ' ', name) });
    }
    Vector<String> rootReasons(nodeCount);
    for (size_t r = 0; r + 2 < roots->length(); r += 3) {
        auto index = idToIndex.find(integerAt(*roots, r) + 1);
        if (index == idToIndex.end())
            continue;
        auto reason = stringAt(*labels, integerAt(*roots, r + 1));
        auto reachability = integerAt(*roots, r + 2);
        if (reachability)
            reason = makeString(reason, " ("_s, stringAt(*labels, reachability), ')');
        auto& rootReason = rootReasons[index->value];
        rootReason = rootReason.isNull() ? reason : makeString(rootReason, ", "_s, reason);
    }

    StringBuilder output;
    output.append("=== GC DOM retaining paths of frameless documents ("_s, label, ")\n"_s);
    for (auto& [address, url] : targets) {
        auto target = addressToIndex.find(address);
        if (target == addressToIndex.end())
            continue;
        Vector<std::optional<std::pair<unsigned, String>>> parent(nodeCount);
        Deque<unsigned> queue;
        parent[target->value] = std::pair<unsigned, String> { target->value, String() };
        queue.append(target->value);
        Vector<unsigned> found;
        Vector<unsigned> conditional;
        // Roots that are only reachable because of opaque roots or output constraints (weak handle owners, the
        // conditional-root and pending-activity constraints, custom marks) are usually kept by the document itself:
        // note them, and keep looking for unconditional ones.
        auto isConditional = [](const String& reason) {
            return reason.startsWith("WeakSets"_s) || reason.startsWith("DOMConditionalRoots"_s) || reason.startsWith("DOMGCOutput"_s);
        };
        while (!queue.isEmpty() && found.size() < 3) {
            unsigned current = queue.takeFirst();
            // Conservative roots are not recorded in the snapshot: a marked cell that nothing references was
            // most likely found on a stack.
            // (Not the snapshot's synthetic <root> node, address 0: its edges lead to the roots, whose reasons are
            // recorded on them. Reaching it means the path went through a conditional root, which is noted below.)
            if (rootReasons[current].isNull() && incoming[current].isEmpty() && addresses[current])
                rootReasons[current] = "no recorded root (conservative scan?)"_s;
            if (!rootReasons[current].isNull()) {
                if (!isConditional(rootReasons[current])) {
                    found.append(current);
                    continue;
                }
                if (conditional.size() < 3)
                    conditional.append(current);
            }
            for (auto& [from, edgeName] : incoming[current]) {
                if (parent[from])
                    continue;
                parent[from] = std::pair<unsigned, String> { current, edgeName };
                queue.append(from);
            }
        }
        output.append("Document "_s, url, " ("_s, descriptions[target->value], "): "_s, found.size(), " path(s)\n"_s);
        if (found.isEmpty()) {
            Vector<std::pair<uintptr_t, unsigned>> reachingCells;
            for (size_t i = 0; i < nodeCount; ++i) {
                if (parent[i] && addresses[i])
                    reachingCells.append({ addresses[i], static_cast<unsigned>(i) });
            }
            output.append(describeStackSlotsPointingIntoAny(WTF::move(reachingCells), descriptions));
        }
        if (found.isEmpty())
            found = WTF::move(conditional);
        for (auto root : found) {
            output.append("  ROOT "_s, rootReasons[root], '\n');
            bool locateOnStack = rootReasons[root].startsWith("no recorded root"_s);
            for (unsigned i = root; ; ) {
                auto& step = *parent[i];
                output.append("    "_s, descriptions[i]);
                if (auto address = addresses[i]; locateOnStack && address) {
                    output.append('\n', describeStackSlotsPointingInto(address));
                    locateOnStack = false;
                }
                if (i == target->value) {
                    output.append('\n');
                    break;
                }
                output.append("  --"_s, step.second, "-->\n"_s);
                i = step.first;
            }
        }
    }
    // "temporary": one file per process in this process's temporary directory (which the sandbox lets it write), named
    // GCDOMLeakPaths-<random>; anything else names a file to append to, and when that cannot be opened the dump goes
    // to stderr (which run-webkit-tests saves with the next test's output, if any).
    if (StringView::fromLatin1(outputPath) == "temporary"_s) {
        static NeverDestroyed<FileSystem::FileHandle> temporaryFile = [] {
            auto [path, handle] = FileSystem::openTemporaryFile("GCDOMLeakPaths"_s);
            dataLogLn("GC DOM leak paths: ", path);
            return WTF::move(handle);
        }();
        if (temporaryFile.get()) {
            temporaryFile->write(utf8Bytes(makeString("pid "_s, getpid(), ' ', output.toString())).span());
            return;
        }
    }
    auto handle = FileSystem::openFile(String::fromUTF8(outputPath), FileSystem::FileOpenMode::ReadWrite);
    if (handle) {
        handle.seek(0, FileSystem::FileSeekOrigin::End);
        handle.write(utf8Bytes(output.toString()).span());
    } else
        dataLog(output.toString());
}

Vector<String> gcDOMPinnedObjects()
{
    return WTF::map(gcDOMHeap(commonVM()).pinnedObjectsForTesting(), [](const auto& entry) {
        return makeString(entry.first, ' ', entry.second);
    });
}

} // namespace WebCoreTestSupport
