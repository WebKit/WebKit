/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include "config.h"

#include "Helpers/Utilities.h"
#include "Test.h"
#include "TestPageHarness.h"
#include <JavaScriptCore/AbstractSlotVisitor.h>
#include <JavaScriptCore/DeferGCInlines.h>
#include <JavaScriptCore/InitializeThreading.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/MarkedBlock.h>
#include <JavaScriptCore/Options.h>
#include <JavaScriptCore/PreciseAllocation.h>
#include <JavaScriptCore/VM.h>
#include <WebCore/ActiveDOMObject.h>
#include <WebCore/CommonVM.h>
#include <WebCore/DOMWrapperWorld.h>
#include <WebCore/DocumentInlines.h>
#include <WebCore/ElementInlines.h>
#include <WebCore/EmptyClients.h>
#include <WebCore/Event.h>
#include <WebCore/EventTargetInlines.h>
#include <WebCore/EventTargetInterfaces.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCDOMHeap.h>
#include <WebCore/GCFinalization.h>
#include <WebCore/GCOwnedDataScope.h>
#include <WebCore/GCPersistent.h>
#include <WebCore/GCPersistentSet.h>
#include <WebCore/GCRootedContainers.h>
#include <WebCore/GCRootedMalloc.h>
#include <WebCore/GCWeak.h>
#include <WebCore/GCWeakMember.h>
#include <WebCore/HTMLBodyElement.h>
#include <WebCore/HTMLCanvasElement.h>
#include <WebCore/HTMLDivElement.h>
#include <WebCore/HTMLHtmlElement.h>
#include <WebCore/HTMLNames.h>
#include <WebCore/IDBBindingUtilities.h>
#include <WebCore/JSDOMGlobalObject.h>
#include <WebCore/JSOffscreenCanvas.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/NodeInlines.h>
#include <WebCore/NodeLink.h>
#include <WebCore/OffscreenCanvas.h>
#include <WebCore/PageConfiguration.h>
#include <WebCore/ProcessWarming.h>
#include <WebCore/ScriptController.h>
#include <WebCore/ScriptExecutionContext.h>
#include <WebCore/Settings.h>
#include <WebCore/ShadowRoot.h>
#if ENABLE(VIDEO)
#include <WebCore/TrackBase.h>
#endif
#include <WebCoreTestSupport/GCTestEventTarget.h>
#include <WebCoreTestSupport/GCTestObject.h>
#include <optional>
#include <pal/SessionID.h>
#include <wtf/CheckedPtr.h>
#include <wtf/HashMap.h>
#include <wtf/HashSet.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RetainPtr.h>
#include <wtf/Scope.h>
#include <wtf/SetForScope.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Threading.h>
#include <wtf/Variant.h>
#include <wtf/WeakPtr.h>

#if ASAN_ENABLED
#include <sanitizer/asan_interface.h>
#endif

namespace TestWebKitAPI {

using namespace WebCore;

static constexpr unsigned conservativeSlack = 3;

template<typename T>
class TestPin {
public:
    TestPin(T& object)
        : m_persistent(&object)
    {
    }
    TestPin(const TestPin&) = default;
    TestPin(TestPin&&) = default;
    ~TestPin() = default;
    TestPin& operator=(const TestPin&) = default;
    TestPin& operator=(TestPin&&) = default;
    T* operator->() const { return m_persistent.get(); }
    T& operator*() const { return *m_persistent; }
    T& get() const { return *m_persistent; }
    T* ptr() const { return m_persistent.get(); }
    operator T&() const { return *m_persistent; }
    TestPin copyRef() const { return *this; }
private:
    GCPersistent<T> m_persistent;
};

template<typename T>
TestPin(T&) -> TestPin<T>;

template<typename T>
class TestPinPtr {
public:
    TestPinPtr() = default;
    TestPinPtr(std::nullptr_t) { }
    TestPinPtr(T* ptr)
        : m_persistent(ptr)
    {
    }
    TestPinPtr(T& object)
        : m_persistent(&object)
    {
    }
    TestPinPtr(const TestPin<T>& pin)
        : m_persistent(pin.ptr())
    {
    }
    TestPinPtr(const TestPinPtr&) = default;
    TestPinPtr(TestPinPtr&&) = default;
    ~TestPinPtr() = default;
    TestPinPtr& operator=(std::nullptr_t)
    {
        m_persistent = nullptr;
        return *this;
    }
    TestPinPtr& operator=(T* ptr)
    {
        m_persistent = ptr;
        return *this;
    }
    TestPinPtr& operator=(const TestPin<T>& pin)
    {
        m_persistent = pin.ptr();
        return *this;
    }
    TestPinPtr& operator=(const TestPinPtr&) = default;
    TestPinPtr& operator=(TestPinPtr&&) = default;
    T* get() const { return m_persistent.get(); }
    T* operator->() const { return m_persistent.get(); }
    T& operator*() const { return *m_persistent; }
    explicit operator bool() const { return static_cast<bool>(m_persistent); }
private:
    GCPersistent<T> m_persistent;
};

template<typename T>
TestPinPtr(T*) -> TestPinPtr<T>;
template<typename T>
TestPinPtr(T&) -> TestPinPtr<T>;

static JSC::VM& mainThreadVM()
{
    WTF::initializeMainThread();
    JSC::initialize();
    return commonVM();
}

static void collectAndSweep(JSC::VM& vm)
{
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    vm.heap.assertIsAccessHolder();
    vm.heap.sweepSynchronously();
    drainDeferredGCWork();
}

NEVER_INLINE static void clobberStack()
{
    volatile char buffer[8192];
    for (auto& byte : buffer)
        byte = 0;
}

NEVER_INLINE static void createUnpinnedObjects(unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        GCTestObject::create();
}

NEVER_INLINE static void createPinnedObjects(Vector<TestPin<GCTestObject>>& pins, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        pins.append(GCTestObject::create(makeString("pinned"_s, i)));
}

TEST(GCDOM, PersistentRootAndReleaseAcrossFullCollection)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();
    size_t persistentBase = heap.livePersistentCount();

    Vector<GCPersistent<GCTestObject>> persistents;
    for (unsigned i = 0; i < 100; ++i)
        persistents.append(&GCTestObject::create(makeString("pinned"_s, i)));
    createUnpinnedObjects(100);
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + 100);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_GE(GCTestObject::liveCount(), base + 100);
    EXPECT_LE(GCTestObject::liveCount(), base + 100 + conservativeSlack);
    for (unsigned i = 0; i < persistents.size(); ++i)
        EXPECT_EQ(persistents[i]->name(), makeString("pinned"_s, i));

    unsigned pinnedTestObjects = 0;
    for (auto& [name, count] : heap.pinnedObjectsForTesting()) {
        if (name == "GCTestObject"_s) {
            ++pinnedTestObjects;
            EXPECT_EQ(count, 1u);
        }
    }
    EXPECT_GE(pinnedTestObjects, 100u);

    GCPersistent<GCTestObject> extra = persistents[0];
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + 101);
    bool sawCountTwo = false;
    for (auto& [cell, name, count] : heap.pinnedCellsForTesting()) {
        if (cell == gcCell(*extra) && name == "GCTestObject"_s && count == 2u)
            sawCountTwo = true;
    }
    EXPECT_TRUE(sawCountTwo);
    persistents.clear();
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), base + 1 + conservativeSlack);
    EXPECT_EQ(extra->name(), "pinned0"_s);

    auto* rawExtra = extra.get();
    extra.clear();
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    collectAndSweep(vm);
    extra = rawExtra;
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
    collectAndSweep(vm);
    EXPECT_EQ(extra->name(), "pinned0"_s);
}

NEVER_INLINE static void createWeaklyHeldObjects(Vector<WeakPtr<GCTestObject>>& weakPtrs, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& object = GCTestObject::create();
        weakPtrs.append(object);
    }
}

TEST(GCDOM, WeakPointersClearedBeforeSweep)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);

    TestPin pinned = GCTestObject::create("pinned"_s);
    WeakPtr<GCTestObject> weakToPinned = pinned.get();
    Vector<WeakPtr<GCTestObject>> weakPtrs;
    createWeaklyHeldObjects(weakPtrs, 50);
    clobberStack();

    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    unsigned cleared = 0;
    for (auto& weakPtr : weakPtrs) {
        if (!weakPtr)
            ++cleared;
    }
    EXPECT_GE(cleared, 50 - conservativeSlack);
    EXPECT_EQ(weakToPinned.get(), pinned.ptr());

    pinned->setWeakTarget(&GCTestObject::create("target"_s));
    clobberStack();
    collectAndSweep(vm);
    if (auto* target = pinned->weakTarget())
        EXPECT_EQ(target->name(), "target"_s);
    else
        SUCCEED();
}

NEVER_INLINE static void createHolderWithGCEventTarget(unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& holder = GCTestObject::create();
        holder.setGcEventTarget(&GCTestEventTarget::create());
    }
}

#if ASAN_ENABLED
NEVER_INLINE static void createObjectsAndRecordAddresses(Vector<WeakPtr<GCTestObject>>& weakPtrs, Vector<const GCTestObject*>& addresses, unsigned count, Vector<TestPin<GCTestObject>>* pinEveryTenth = nullptr)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& object = GCTestObject::create(makeString("dead"_s, i));
        if (pinEveryTenth && !(i % 10)) {
            pinEveryTenth->append(object);
            continue;
        }
        weakPtrs.append(object);
        addresses.append(&object);
    }
}

TEST(GCDOM, ASanPoisonsSweptObjectsUntilReallocated)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);

    Vector<TestPin<GCTestObject>> blockKeepers;
    Vector<WeakPtr<GCTestObject>> weakPtrs;
    Vector<const GCTestObject*> addresses;
    createObjectsAndRecordAddresses(weakPtrs, addresses, 110, &blockKeepers);
    for (auto* address : addresses)
        EXPECT_FALSE(__asan_region_is_poisoned(const_cast<GCTestObject*>(address), sizeof(GCTestObject)));
    clobberStack();
    collectAndSweep(vm);

    unsigned poisoned = 0;
    for (unsigned i = 0; i < addresses.size(); ++i) {
        if (weakPtrs[i])
            continue;
        auto* body = const_cast<GCTestObject*>(addresses[i]);
        auto* header = std::bit_cast<char*>(body) - 16;
        EXPECT_TRUE(__asan_address_is_poisoned(body));
        EXPECT_TRUE(__asan_address_is_poisoned(std::bit_cast<char*>(body) + sizeof(GCTestObject) - 1));
        EXPECT_FALSE(__asan_region_is_poisoned(header, 16));
        ++poisoned;
    }
    EXPECT_GE(poisoned, 99 - conservativeSlack);

    Vector<TestPin<GCTestObject>> pins;
    createPinnedObjects(pins, 200);
    HashSet<const void*> deadAddresses;
    for (auto* address : addresses)
        deadAddresses.add(address);
    unsigned reused = 0;
    for (auto& object : pins) {
        EXPECT_FALSE(__asan_region_is_poisoned(const_cast<GCTestObject*>(object.ptr()), sizeof(GCTestObject)));
        if (deadAddresses.contains(object.ptr()))
            ++reused;
    }
    EXPECT_GT(reused, 0u);

    pins.clear();
    blockKeepers.clear();
    clobberStack();
    collectAndSweep(vm);
    clobberStack();
    collectAndSweep(vm);
}

TEST(GCDOMDeathTest, ASanReportsUseOfSweptObject)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    ASSERT_DEATH_IF_SUPPORTED({
        auto& vm = mainThreadVM();
        JSC::JSLockHolder lock(vm);
        Vector<WeakPtr<GCTestObject>> weakPtrs;
        Vector<const GCTestObject*> objects;
        createObjectsAndRecordAddresses(weakPtrs, objects, 16);
        clobberStack();
        collectAndSweep(vm);
        for (auto* object : objects)
            EXPECT_FALSE(object->name().isNull());
    }, "use-after-poison");
}
#endif // ASAN_ENABLED

TEST(GCDOM, DynamicMemberWithGCReferent)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned baseObjects = GCTestObject::liveCount();
    unsigned baseTargets = GCTestEventTarget::liveCount();

    TestPin holder = GCTestObject::create();
    holder->setGcEventTarget(&GCTestEventTarget::create("kept"_s));
    EXPECT_TRUE(holder->gcEventTarget());
    EXPECT_FALSE(holder->eventTargetNode());
    clobberStack();
    collectAndSweep(vm);
    ASSERT_TRUE(holder->gcEventTarget());
    EXPECT_EQ(holder->gcEventTarget()->name(), "kept"_s);

    createHolderWithGCEventTarget(50);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), baseObjects + 1 + conservativeSlack);
    EXPECT_LE(GCTestEventTarget::liveCount(), baseTargets + 1 + conservativeSlack);

    holder->setGcEventTarget(nullptr);
    EXPECT_FALSE(holder->gcEventTarget());
}

NEVER_INLINE static void appendGarbageChildren(GCTestObject& holder, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        holder.appendChild(GCTestObject::create(makeString("child"_s, i)));
    holder.setStrongTarget(&GCTestObject::create("strong"_s));
}

TEST(GCDOM, GCMemberAndVectorTraceGCReferents)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();

    TestPin holder = GCTestObject::create();
    appendGarbageChildren(holder, 20);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_EQ(GCTestObject::liveCount(), base + 22);
    ASSERT_EQ(holder->childCount(), 20u);
    for (unsigned i = 0; i < 20; ++i)
        EXPECT_EQ(holder->childAt(i)->name(), makeString("child"_s, i));
    EXPECT_EQ(holder->strongTarget()->name(), "strong"_s);

    holder->clearChildren();
    holder->setStrongTarget(nullptr);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), base + 1 + conservativeSlack);
}

NEVER_INLINE static void insertGarbageChildren(GCTestObject& holder, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        holder.insertChild(0, GCTestObject::create(makeString("child"_s, i)));
}

NEVER_INLINE static WeakPtr<GCTestObject> rearrangeChildren(GCTestObject& holder)
{
    holder.moveChild(0, 9);
    holder.moveChild(8, 0);
    WeakPtr removedChild = *holder.childAt(1);
    holder.removeChildAt(1);
    return removedChild;
}

TEST(GCDOM, GCMemberVectorInsertRemoveAndMove)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();

    TestPin holder = GCTestObject::create();
    insertGarbageChildren(holder, 10);
    auto removedChild = rearrangeChildren(holder);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), base + 10);
    EXPECT_GE(GCTestObject::liveCount(), 10u);
    EXPECT_FALSE(removedChild);
    ASSERT_EQ(holder->childCount(), 9u);
    EXPECT_EQ(holder->childAt(0)->name(), "child0"_s);
    for (unsigned i = 1; i < 8; ++i)
        EXPECT_EQ(holder->childAt(i)->name(), makeString("child"_s, 8 - i));
    EXPECT_EQ(holder->childAt(8)->name(), "child9"_s);
    EXPECT_EQ(holder->childIndex(*holder->childAt(4)), 4u);
    EXPECT_EQ(holder->childIndex(holder.get()), notFound);

    while (holder->childCount())
        holder->removeChildAt(holder->childCount() - 1);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), base + 1 + conservativeSlack);
}

NEVER_INLINE static void mutateMembers(GCTestObject& holder, unsigned iteration)
{
    holder.setStrongTarget(&GCTestObject::create(makeString("strong"_s, iteration)));
    holder.appendChild(GCTestObject::create(makeString("child"_s, iteration)));
    if (!(iteration % 50))
        holder.clearChildren();
    if (auto* target = holder.strongTarget())
        target->setStrongTarget(&GCTestObject::create(makeString("grandchild"_s, iteration)));
}

TEST(GCDOM, BarrieredStoresWhileCollecting)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin holder = GCTestObject::create("holder"_s);
    for (unsigned i = 0; i < 2000; ++i) {
        mutateMembers(holder, i);
        if (!(i % 500))
            vm.heap.collectNow(JSC::Async, JSC::CollectionScope::Eden);
        ASSERT_EQ(holder->strongTarget()->name(), makeString("strong"_s, i));
        ASSERT_EQ(holder->strongTarget()->strongTarget()->name(), makeString("grandchild"_s, i));
    }
    collectAndSweep(vm);
    EXPECT_EQ(holder->strongTarget()->name(), "strong1999"_s);
    EXPECT_EQ(holder->childCount(), 49u);
    for (unsigned i = 0; i < holder->childCount(); ++i)
        EXPECT_EQ(holder->childAt(i)->name(), makeString("child"_s, 1951 + i));
    if (JSC::Options::verifyEmbedderTracing())
        EXPECT_GT(gcDOMHeap(vm).verifiedCellCountForTesting(), 0u);
}

static TestPin<Document> createDocument()
{
    ProcessWarming::initializeNames();
    auto settings = Settings::create(nullptr);
    TestPin document = Document::create(settings.get(), aboutBlankURL());
    auto& documentElement = HTMLHtmlElement::create(document);
    document->appendChild(documentElement);
    auto& body = HTMLBodyElement::create(document);
    documentElement.appendChild(body);
    return document;
}

TEST(GCDOM, ConditionalRootIsNotRootedWhenUnexposed)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();
    auto conditionalBefore = gcDOMHeap(vm).conditionalListSizeForTesting();

    {
        auto& holder = GCTestObject::create();
        holder.setNode(document->body());
    }
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), base + conservativeSlack);
    EXPECT_EQ(gcDOMHeap(vm).conditionalListSizeForTesting(), conditionalBefore);
}

TEST(GCDOMDeathTest, AllocationDuringSweepCrashes)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    ASSERT_DEATH_IF_SUPPORTED({
        auto& vm = mainThreadVM();
        JSC::JSLockHolder lock(vm);
        auto& object = GCTestObject::create();
        GCSweepScope scope(gcCell(object));
        GCTestObject::create();
    }, "");
}

TEST(GCDOMDeathTest, AllocationOfAnotherTypeAtSweepTimeCrashesWhenChecked)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    setenv("WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION", "1", 1);
    ASSERT_DEATH_IF_SUPPORTED({
        auto& vm = mainThreadVM();
        JSC::JSLockHolder lock(vm);
        auto& object = GCTestObject::create();
        GCSweepScope scope(gcCell(object));
        GCTestEventTarget::create();
    }, "");
    unsetenv("WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION");
}

TEST(GCDOM, DeferUntilAfterSweepAtSweepTime)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    EXPECT_FALSE(isAtSweepTime());
    bool didRun = false;
    deferUntilAfterSweep([&] {
        didRun = true;
    });
    EXPECT_TRUE(didRun);

    didRun = false;
    auto& object = GCTestObject::create();
    {
        GCSweepScope scope(gcCell(object));
        EXPECT_TRUE(isAtSweepTime());
        deferUntilAfterSweep([&] {
            didRun = true;
        });
        EXPECT_FALSE(didRun);
    }
    drainDeferredGCWork(vm);
    EXPECT_TRUE(didRun);
}

TEST(GCDOM, WorkerVMTeardownWithPins)
{
    mainThreadVM();
    unsigned base = GCTestObject::liveCount();
    unsigned liveAfterTeardown = 0;
    unsigned liveBeforeTeardown = 0;

    Thread::create("GCDOM worker"_s, [&] {
        RefPtr vm = JSC::VM::create(JSC::HeapType::Small);
        {
            JSC::JSLockHolder lock(*vm);
            initializeWorkerDOMVMForTesting(*vm);
            setThreadDefaultDOMVM(vm.get());
            EXPECT_EQ(&currentThreadDOMVM(), vm.get());

            Vector<TestPin<GCTestObject>> pins;
            createPinnedObjects(pins, 30);
            createUnpinnedObjects(30);
            for (unsigned i = 0; i < 10; ++i)
                pins[i]->appendChild(pins[i + 10].get());
            vm->heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
            vm->heap.assertIsAccessHolder();
            vm->heap.sweepSynchronously();
            liveBeforeTeardown = GCTestObject::liveCount();

            pins.clear();
            vm = nullptr;
        }
        setThreadDefaultDOMVM(nullptr);
        liveAfterTeardown = GCTestObject::liveCount();
    })->waitForCompletion();

    EXPECT_GE(liveBeforeTeardown, base + 30);
    EXPECT_EQ(liveAfterTeardown, base);
}

TEST(GCDOM, VMSelection)
{
    auto& vm = mainThreadVM();
    EXPECT_EQ(&currentThreadDOMVM(), &vm);

    Thread::create("GCDOM no VM"_s, [] {
        EXPECT_EQ(currentThreadDOMVMIfExists(), nullptr);
    })->waitForCompletion();

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder lock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        {
            GCDOMVMScope scope(*otherVM);
            EXPECT_EQ(&currentThreadDOMVM(), otherVM.get());
            auto& object = GCTestObject::create();
            EXPECT_EQ(gcCell(object)->heap(), &otherVM->heap);
        }
        EXPECT_EQ(&currentThreadDOMVM(), &vm);
        otherVM = nullptr;
    }
}

NEVER_INLINE static void relinkToNewObject(GCTestObject& holder, unsigned iteration)
{
    holder.setLink(&GCTestObject::create(makeString("linked"_s, iteration)));
}

TEST(GCDOM, GCLinkIsTracedAndBarriered)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();

    TestPin holder = GCTestObject::create("holder"_s);
    EXPECT_EQ(holder->link(), nullptr);
    for (unsigned i = 0; i < 1000; ++i) {
        relinkToNewObject(holder, i);
        if (!(i % 250))
            vm.heap.collectNow(JSC::Async, JSC::CollectionScope::Eden);
        ASSERT_EQ(holder->link()->name(), makeString("linked"_s, i));
    }
    clobberStack();
    collectAndSweep(vm);
    ASSERT_TRUE(holder->link());
    EXPECT_EQ(holder->link()->name(), "linked999"_s);
    EXPECT_LE(GCTestObject::liveCount(), base + 2 + conservativeSlack);

    holder->setLink(nullptr);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), base + 1 + conservativeSlack);
}

NEVER_INLINE static void createDetachedSubtree(Document& document, WeakPtr<Node, WeakPtrImplWithEventTargetData>& parentWeak, WeakPtr<Node, WeakPtrImplWithEventTargetData>& childWeak, TestPinPtr<Node>* childPin)
{
    auto& parent = HTMLDivElement::create(document);
    auto& child = HTMLDivElement::create(document);
    parent.appendChild(child);
    parentWeak = parent;
    childWeak = child;
    if (childPin)
        *childPin = &child;
}

TEST(GCDOM, NodesAreTracedNotPinned)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    static_assert(IsGCAllocated<Node>);
    static_assert(GCMemberTraits<Element>::kind == GCMemberKind::GCAllocated);

    WeakPtr<Node, WeakPtrImplWithEventTargetData> parent;
    WeakPtr<Node, WeakPtrImplWithEventTargetData> child;
    TestPinPtr<Node> childPin;
    size_t persistentBase = gcDOMHeap(vm).livePersistentCount();
    createDetachedSubtree(document, parent, child, &childPin);
    EXPECT_EQ(gcDOMHeap(vm).livePersistentCount(), persistentBase + 1);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_TRUE(child);
    EXPECT_TRUE(parent);
    childPin = nullptr;
    EXPECT_EQ(gcDOMHeap(vm).livePersistentCount(), persistentBase);

    WeakPtr<Node, WeakPtrImplWithEventTargetData> otherParent;
    WeakPtr<Node, WeakPtrImplWithEventTargetData> otherChild;
    createDetachedSubtree(document, otherParent, otherChild, nullptr);
    clobberStack();
    collectAndSweep(vm);
    unsigned survivors = !!parent + !!child + !!otherParent + !!otherChild;
    EXPECT_LE(survivors, conservativeSlack);
}

NEVER_INLINE static void createUnpinnedNodes(Document& document, Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>>& weakPtrs, unsigned count, ContainerNode* parent)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weakPtrs.append(node);
        if (parent)
            parent->appendChild(node);
    }
}

TEST(GCDOM, NodesAreConstructedUnpinned)
{
    static_assert(sizeof(GCObject) == 1);
    static_assert(!GCObject::gcFlagsByteOffset());

    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    size_t persistentBase = heap.livePersistentCount();
    {
        auto& node = HTMLDivElement::create(document);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
        {
            GCPersistent<Node> persistent { &node };
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
        }
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    }

    Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>> garbage;
    Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>> inTree;
    TestPin container = HTMLDivElement::create(document);
    createUnpinnedNodes(document, garbage, 100, nullptr);
    createUnpinnedNodes(document, inTree, 100, container.ptr());
    clobberStack();
    collectAndSweep(vm);
    unsigned survivors = 0;
    for (auto& weak : garbage)
        survivors += !!weak;
    EXPECT_LE(survivors, conservativeSlack);
    for (auto& weak : inTree)
        EXPECT_TRUE(weak);

    auto& onStack = HTMLDivElement::create(document);
    WeakPtr<Node, WeakPtrImplWithEventTargetData> onStackWeak = onStack;
    size_t persistentsBeforeOnStackGC = heap.livePersistentCount();
    collectAndSweep(vm);
    EXPECT_EQ(onStackWeak.get(), &onStack);
    EXPECT_EQ(heap.livePersistentCount(), persistentsBeforeOnStackGC);
}

using TestRootedNodeVector = Vector<Node*, 2, CrashOnOverflow, 16, GCRootedMalloc>;

NEVER_INLINE static void appendUnpinnedNodes(Document& document, TestRootedNodeVector& pointers, Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>>& weakPtrs, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weakPtrs.append(node);
        pointers.append(&node);
    }
}

TEST(GCDOM, RootedBufferMarksItsOutOfLineBuffer)
{
    static_assert(std::same_as<NodeVector, GCRootedVector<Node*, initialNodeVectorSize>>);
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);

    Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>> weakPtrs;
    {
        TestRootedNodeVector pointers;
        appendUnpinnedNodes(document, pointers, weakPtrs, 2);
        EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
        appendUnpinnedNodes(document, pointers, weakPtrs, 98);
        EXPECT_EQ(heap.rootedBufferCountForTesting(), 1u);
        clobberStack();
        collectAndSweep(vm);
        for (auto& weak : weakPtrs)
            EXPECT_TRUE(weak);
    }
    EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);

    clobberStack();
    collectAndSweep(vm);
    unsigned survivors = 0;
    for (auto& weak : weakPtrs)
        survivors += !!weak;
    EXPECT_LE(survivors, conservativeSlack + 2);
}

TEST(GCDOM, NodesOfWeakListedClassesAreListedAtConstruction)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    for (unsigned i = 0; i < 3; ++i) {
        auto& input = document->createElement(HTMLNames::inputTag, false);
        EXPECT_TRUE(input.hasGCFlag(GCObjectFlag::WeakListed));
        auto& div = HTMLDivElement::create(document);
        EXPECT_FALSE(div.hasGCFlag(GCObjectFlag::WeakListed));
    }
}

TEST(GCDOM, TreeScopeMemberIsTraced)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    static_assert(GCMemberTraits<TreeScope>::kind == GCMemberKind::GCAllocated);

    TestPin holder = GCTestObject::create();
    auto& heap = gcDOMHeap(vm);
    size_t persistentBase = heap.livePersistentCount();
    holder->setTreeScope(document.ptr());
    EXPECT_EQ(holder->treeScope(), static_cast<TreeScope*>(document.ptr()));
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_EQ(holder->treeScope(), static_cast<TreeScope*>(document.ptr()));
    holder->setTreeScope(nullptr);
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);
}

NEVER_INLINE static void createWeaklyHeldPinnedObjects(Vector<TestPin<GCTestObject>>& pins, Vector<WeakPtr<GCTestObject>>& weakPtrs, unsigned count, ASCIILiteral prefix)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin object = GCTestObject::create(makeString(prefix, i));
        weakPtrs.append(object.get());
        pins.append(WTF::move(object));
    }
}

TEST(GCDOM, ListUpkeepGivesBackWeakListCapacity)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    heap.runListUpkeep(GCDOMHeap::ListUpkeep::All);
    size_t weakListSizeBefore = heap.weakListSizeForTesting();
    bool gcStress = JSC::Options::slowPathAllocsBetweenGCs();

    constexpr unsigned count = 40000;
    Vector<TestPin<GCTestObject>> pins;
    Vector<WeakPtr<GCTestObject>> weakPtrs;
    createWeaklyHeldPinnedObjects(pins, weakPtrs, count, "upkeep"_s);
    collectAndSweep(vm);
    pins.clear();

    clobberStack();
    collectAndSweep(vm);
    unsigned cleared = 0;
    for (auto& weakPtr : weakPtrs)
        cleared += !weakPtr;
    EXPECT_GE(cleared, count - conservativeSlack);
    EXPECT_LE(heap.weakListSizeForTesting(), weakListSizeBefore + conservativeSlack);
    if (!gcStress)
        EXPECT_GE(heap.weakListCapacityForTesting(), static_cast<size_t>(count));
    heap.runListUpkeep(GCDOMHeap::ListUpkeep::IfWasteful);
    EXPECT_LT(heap.weakListCapacityForTesting(), static_cast<size_t>(count / 2));
}

TEST(GCDOM, DocumentCheckedPtrViaScriptExecutionContextIsNoOp)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);

    TestPin document = createDocument();
    size_t persistentBase = heap.livePersistentCount();
    EXPECT_EQ(document->checkedPtrCount(), 1u);
    {
        CheckedPtr<ScriptExecutionContext> checked { document.ptr() };
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
        EXPECT_EQ(document->checkedPtrCountWithoutThreadCheck(), 1u);
    }
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);

    auto& object = GCTestObject::create();
    EXPECT_FALSE(object.isGCExposed());
}

NEVER_INLINE static void createObjectsWithTwoWeakFactories(Vector<WeakPtr<GCTestObject>>& primary, Vector<WeakPtr<GCTestWeakBase>>& secondary, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin object = GCTestObjectWithListedWeakBase::create();
        if (i % 2)
            primary.append(static_cast<GCTestObject&>(object.get()));
        secondary.append(static_cast<GCTestWeakBase&>(object.get()));
    }
}

TEST(GCDOM, WeakPointersOfEveryListedFactoryAreCleared)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    EXPECT_EQ(heap.youngWeakCountForTesting(), 0u);

    SetForScope verify(shouldVerifyGCWeakPtrFactories, true);

    size_t weakListSize = heap.weakListSizeForTesting();
    {
        TestPin object = GCTestObjectWithListedWeakBase::create();
        size_t sizeAfterCreation = heap.weakListSizeForTesting();
        if (!JSC::Options::slowPathAllocsBetweenGCs())
            EXPECT_EQ(sizeAfterCreation, weakListSize + 1);
        WeakPtr<GCTestWeakBase> secondary = static_cast<GCTestWeakBase&>(object.get());
        WeakPtr<GCTestObject> primary = static_cast<GCTestObject&>(object.get());
        EXPECT_EQ(heap.weakListSizeForTesting(), sizeAfterCreation);
    }

    Vector<WeakPtr<GCTestObject>> primary;
    Vector<WeakPtr<GCTestWeakBase>> secondary;
    createObjectsWithTwoWeakFactories(primary, secondary, 50);
    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    unsigned cleared = 0;
    for (auto& weakPtr : secondary)
        cleared += !weakPtr;
    EXPECT_GE(cleared, 50 - conservativeSlack);
    cleared = 0;
    for (auto& weakPtr : primary)
        cleared += !weakPtr;
    EXPECT_GE(cleared, 25 - conservativeSlack);
    EXPECT_EQ(heap.youngWeakCountForTesting(), 0u);
    collectAndSweep(vm);
}

NEVER_INLINE static void createWeaklyHeldObjectsAndKeepSome(Vector<TestPin<GCTestObject>>& kept, Vector<WeakPtr<GCTestObject>>& weakPtrs, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin object = GCTestObject::create(makeString("weak"_s, i));
        weakPtrs.append(object.get());
        if (!(i % 2))
            kept.append(WTF::move(object));
    }
}

TEST(GCDOM, WeakListYoungPart)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    Vector<TestPin<GCTestObject>> oldObjects;
    Vector<WeakPtr<GCTestObject>> oldWeakPtrs;
    createWeaklyHeldObjectsAndKeepSome(oldObjects, oldWeakPtrs, 40);
    collectAndSweep(vm);
    EXPECT_EQ(heap.youngWeakCountForTesting(), 0u);

    Vector<TestPin<GCTestObject>> youngObjects;
    Vector<WeakPtr<GCTestObject>> youngWeakPtrs;
    createWeaklyHeldObjectsAndKeepSome(youngObjects, youngWeakPtrs, 40);
    if (!JSC::Options::slowPathAllocsBetweenGCs())
        EXPECT_GE(heap.youngWeakCountForTesting(), 40u);
    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
    EXPECT_EQ(heap.youngWeakCountForTesting(), 0u);
    unsigned cleared = 0;
    for (unsigned i = 0; i < 40; ++i) {
        if (!(i % 2)) {
            ASSERT_TRUE(youngWeakPtrs[i]);
            EXPECT_EQ(youngWeakPtrs[i]->name(), makeString("weak"_s, i));
            ASSERT_TRUE(oldWeakPtrs[i]);
        } else
            cleared += !youngWeakPtrs[i];
    }
    EXPECT_GE(cleared, 20 - conservativeSlack);
}

TEST(GCDOM, ParallelWeakListWalkKeepsLiveEntries)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    constexpr unsigned count = 100000;
    Vector<TestPin<GCTestObject>> kept;
    Vector<WeakPtr<GCTestObject>> weakPtrs;
    createWeaklyHeldObjectsAndKeepSome(kept, weakPtrs, count);
    size_t listSizeBefore = heap.weakListSizeForTesting();
    EXPECT_GE(listSizeBefore, static_cast<size_t>(count));
    clobberStack();

    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    unsigned cleared = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (!(i % 2)) {
            ASSERT_TRUE(weakPtrs[i]);
            EXPECT_EQ(weakPtrs[i]->name(), makeString("weak"_s, i));
        } else
            cleared += !weakPtrs[i];
    }
    EXPECT_GE(cleared, count / 2 - conservativeSlack);
    EXPECT_GE(heap.weakListSizeForTesting(), static_cast<size_t>(count / 2));
    EXPECT_LE(heap.weakListSizeForTesting(), listSizeBefore - (count / 2 - conservativeSlack));

    kept.clear();
    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    unsigned clearedAfterRelease = 0;
    for (unsigned i = 0; i < count; i += 2)
        clearedAfterRelease += !weakPtrs[i];
    EXPECT_GE(clearedAfterRelease, count / 2 - conservativeSlack);
    collectAndSweep(vm);
}

TEST(GCDOMDeathTest, UnlistedWeakPtrBaseCrashes)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    ASSERT_DEATH_IF_SUPPORTED({
        auto& vm = mainThreadVM();
        JSC::JSLockHolder lock(vm);
        shouldVerifyGCWeakPtrFactories = true;
        TestPin object = GCTestObjectWithUnlistedWeakBase::create();
        WeakPtr<GCTestWeakBase> weakPtr = static_cast<GCTestWeakBase&>(object.get());
    }, "GCTestObjectWithUnlistedWeakBase has a WeakPtrFactory at \\+[0-9]+ that is not in its GCWeakPtrBases");
}

NEVER_INLINE static void createUnexposedTargetsWithPendingActivity(unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        GCTestEventTarget::create().setHasPendingActivityForTesting(true);
}

TEST(GCDOM, PendingActivityOfUnexposedObjects)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    unsigned base = GCTestEventTarget::liveCount();
    auto listSize = heap.pendingActivityListSizeForTesting();

    EXPECT_TRUE(GCTestEventTarget::s_gcTypeInfo.hasPendingActivity);
    EXPECT_FALSE(GCTestObject::s_gcTypeInfo.hasPendingActivity);
    {
        TestPin target = GCTestEventTarget::create();
        EXPECT_FALSE(GCTestEventTarget::s_gcTypeInfo.hasPendingActivity(target.ptr()));
        target->setHasPendingActivityForTesting(true);
        EXPECT_TRUE(GCTestEventTarget::s_gcTypeInfo.hasPendingActivity(target.ptr()));
        EXPECT_TRUE(target->hasPendingActivity());
    }

    createUnexposedTargetsWithPendingActivity(30);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestEventTarget::liveCount(), base + conservativeSlack);
    EXPECT_EQ(heap.pendingActivityListSizeForTesting(), listSize);
}

TEST(GCDOM, SixteenByteAlignedObjects)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    EXPECT_EQ(GCTestAlignedObject::s_gcTypeInfo.numberOfLowerTierPreciseCells, 0u);
    EXPECT_EQ(GCTestObject::s_gcTypeInfo.numberOfLowerTierPreciseCells, JSC::JSCell::numberOfLowerTierPreciseCells);

    Vector<TestPin<GCTestAlignedObject>> objects;
    for (unsigned i = 0; i < 2 * JSC::JSCell::numberOfLowerTierPreciseCells + 10; ++i) {
        TestPin object = GCTestAlignedObject::create();
        EXPECT_EQ(std::bit_cast<uintptr_t>(object.ptr()) % 16, 0u);
        EXPECT_EQ(std::bit_cast<uintptr_t>(object->alignedMember()) % 16, 0u);
        EXPECT_FALSE(gcCell(object.get())->isPreciseAllocation());
        objects.append(WTF::move(object));
    }
    collectAndSweep(vm);
    for (auto& object : objects)
        EXPECT_EQ(object->name(), "aligned"_s);
}

static unsigned s_deathCallbacksRun;
static unsigned s_deathCallbacksRunInGCDestructor;

static void deathCallback()
{
    ++s_deathCallbacksRun;
    if (isInGCDestructor())
        ++s_deathCallbacksRunInGCDestructor;
}

NEVER_INLINE static void createObjectsWithDeathCallbacks(unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin object = GCTestObject::create();
        runAfterDeath(object.get(), deathCallback);
    }
}

TEST(GCDOM, DeathCallbacksRunFromTheRunLoopAfterTheGC)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    Util::spinRunLoop(10);
    s_deathCallbacksRun = 0;
    s_deathCallbacksRunInGCDestructor = 0;
    size_t callbacksBefore = heap.deathCallbackCountForTesting();

    bool keptCallbackRan = false;
    TestPin kept = GCTestObject::create("kept"_s);
    runAfterDeath(kept.get(), [&] {
        keptCallbackRan = true;
    });
    createObjectsWithDeathCallbacks(20);
    EXPECT_EQ(heap.deathCallbackCountForTesting(), callbacksBefore + 21);
    clobberStack();

    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    vm.heap.assertIsAccessHolder();
    vm.heap.sweepSynchronously();
    drainDeferredGCWork();
    EXPECT_EQ(s_deathCallbacksRun, 0u);
    Util::spinRunLoop(10);
    EXPECT_GE(s_deathCallbacksRun, 20 - conservativeSlack);
    EXPECT_EQ(s_deathCallbacksRunInGCDestructor, 0u);
    EXPECT_FALSE(keptCallbackRan);

    s_deathCallbacksRun = 0;
    createObjectsWithDeathCallbacks(20);
    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    heap.moveDeathCallbacksOfDeadObjectsToDeferredWork();
    drainDeferredGCWork();
    EXPECT_GE(s_deathCallbacksRun, 20 - conservativeSlack);
    EXPECT_FALSE(keptCallbackRan);
    EXPECT_LE(heap.deathCallbackCountForTesting(), callbacksBefore + 1 + 2 * conservativeSlack);
}

TEST(GCDOM, DeathCallbacksOfNodes)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    static unsigned ran;
    ran = 0;
    TestPinPtr div = HTMLDivElement::create(document);
    runAfterDeath(*div, [] {
        ++ran;
    });
    runAfterDeath(*div, [] {
        ++ran;
    });
    EXPECT_EQ(ran, 0u);
    div = nullptr;
    EXPECT_EQ(ran, 0u);
}

TEST(GCDOM, MainVMDeferredWorkIsSharedBetweenThreads)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    drainDeferredGCWork();
    setMainVMDeferredGCWorkIsSharedForTesting(true);

    TestPin object = GCTestObject::create();
    bool ran = false;
    Thread::create("GCDOM UI thread"_s, [&] {
        GCSweepScope scope(gcCell(object.get()));
        deferUntilAfterSweep([&] {
            ran = true;
        });
    })->waitForCompletion();
    EXPECT_FALSE(ran);
    drainDeferredGCWork();
    EXPECT_TRUE(ran);

    Util::spinRunLoop(2);
    setMainVMDeferredGCWorkIsSharedForTesting(false);
}

TEST(GCDOM, DeferredWorkIsPerVM)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);

        bool mainWorkRan = false;
        bool otherWorkRan = false;
        TestPin mainObject = GCTestObject::create();
        TestPinPtr<GCTestObject> otherObject;
        {
            GCDOMVMScope scope(*otherVM);
            otherObject = &GCTestObject::create();
        }

        {
            GCSweepScope scope(gcCell(mainObject.get()));
            deferUntilAfterSweep([&] {
                mainWorkRan = true;
            });
        }
        {
            GCSweepScope scope(gcCell(*otherObject));
            deferUntilAfterSweep([&] {
                otherWorkRan = true;
            });
        }
        EXPECT_FALSE(mainWorkRan);
        EXPECT_FALSE(otherWorkRan);

        drainDeferredGCWork(*otherVM);
        EXPECT_TRUE(otherWorkRan);
        EXPECT_FALSE(mainWorkRan);

        drainDeferredGCWork();
        EXPECT_TRUE(mainWorkRan);

        otherObject = nullptr;
        otherVM = nullptr;
    }
}

TEST(GCDOM, RunLoopDrainOfDeferredWorkIsTimeSliced)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    drainDeferredGCWork();
    setDeferredGCWorkTimeSliceForTesting(Seconds::fromNanoseconds(1));

    TestPin object = GCTestObject::create();
    Vector<unsigned> ran;
    constexpr unsigned count = 100;
    auto deferWork = [&](unsigned base) {
        GCSweepScope scope(gcCell(object.get()));
        for (unsigned i = 0; i < count; ++i) {
            deferUntilAfterSweep([&ran, i, base] {
                ran.append(base + i);
            });
        }
    };

    deferWork(0);
    EXPECT_TRUE(ran.isEmpty());
    unsigned slicesBefore = deferredGCWorkSliceCountForTesting();
    Util::spinRunLoop(1);
    EXPECT_LT(ran.size(), count);
    EXPECT_TRUE(Util::waitFor([&] {
        return ran.size() == count;
    }));
    EXPECT_GE(deferredGCWorkSliceCountForTesting() - slicesBefore, count / 8 - 1);
    for (unsigned i = 0; i < ran.size(); ++i)
        EXPECT_EQ(ran[i], i);

    deferWork(count);
    drainDeferredGCWork();
    EXPECT_EQ(ran.size(), 2 * count);
    for (unsigned i = 0; i < ran.size(); ++i)
        EXPECT_EQ(ran[i], i);

    setDeferredGCWorkTimeSliceForTesting(std::nullopt);
    Util::spinRunLoop(2);
}

TEST(GCDOM, MainThreadAllocationFastPathReasons)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin object = GCTestObject::create();
    unsigned base = mainThreadGCAllocationSlowPathReasons;
    EXPECT_LE(base, 1u);
    TestPin second = GCTestObject::create();
    EXPECT_EQ(gcCell(second.get())->heap(), &vm.heap);
    {
        GCSweepScope scope(gcCell(object.get()));
        EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, base + 1);
    }
    EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, base);
    {
        GCDOMVMScope scope(vm);
        EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, base);
    }

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        {
            GCDOMVMScope scope(*otherVM);
            EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, base + 1);
            TestPin inOtherVM = GCTestObject::create();
            EXPECT_EQ(gcCell(inOtherVM.get())->heap(), &otherVM->heap);
            {
                GCDOMVMScope nested(vm);
                TestPin inMainVM = GCTestObject::create();
                EXPECT_EQ(gcCell(inMainVM.get())->heap(), &vm.heap);
            }
        }
        EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, base);
        otherVM = nullptr;
    }
    TestPin third = GCTestObject::create();
    EXPECT_EQ(gcCell(third.get())->heap(), &vm.heap);
}

TEST(GCDOM, InlineAllocationPathIsMainThreadOnly)
{
    auto& mainVM = mainThreadVM();
    JSC::JSLockHolder lock(mainVM);
    TestPin warm = GCTestObject::create();
    EXPECT_TRUE(isMainThreadForGCAllocationFast());
    EXPECT_EQ(gcCell(warm.get())->heap(), &mainVM.heap);
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
    auto pointsIntoPthread = [] {
        auto base = currentThreadTSDBaseForGCAllocation();
        auto self = std::bit_cast<uintptr_t>(pthread_self());
        return base >= self && base - self < 4096;
    };
    EXPECT_NE(mainThreadTSDBaseForGCAllocation, 0u);
    EXPECT_EQ(currentThreadTSDBaseForGCAllocation(), mainThreadTSDBaseForGCAllocation);
    EXPECT_TRUE(pointsIntoPthread());
#endif

    constexpr unsigned workerCount = 4;
    std::atomic<unsigned> started { 0 };
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
    std::array<uintptr_t, workerCount> workerTSDBases { };
#endif
    Vector<Ref<Thread>> threads;
    for (unsigned i = 0; i < workerCount; ++i) {
        threads.append(Thread::create("GCDOM allocating worker"_s, [&, i] {
            EXPECT_FALSE(isMainThreadForGCAllocationFast());
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
            workerTSDBases[i] = currentThreadTSDBaseForGCAllocation();
            EXPECT_TRUE(pointsIntoPthread());
#else
            UNUSED_PARAM(i);
#endif
            ++started;
            while (started.load() < workerCount)
                Thread::yield();

            RefPtr vm = JSC::VM::create(JSC::HeapType::Small);
            {
                JSC::JSLockHolder lock(*vm);
                initializeWorkerDOMVMForTesting(*vm);
                setThreadDefaultDOMVM(vm.get());
                EXPECT_FALSE(isMainThreadForGCAllocationFast());
                Vector<TestPin<GCTestObject>> objects;
                for (unsigned j = 0; j < 200; ++j) {
                    TestPin object = GCTestObject::create();
                    EXPECT_EQ(gcCell(object.get())->heap(), &vm->heap);
                    objects.append(WTF::move(object));
                }
                objects.clear();
                vm = nullptr;
            }
            setThreadDefaultDOMVM(nullptr);
        }));
    }
    threads.append(Thread::create("GCDOM thread without a VM"_s, [] {
        EXPECT_FALSE(isMainThreadForGCAllocationFast());
    }));

    Vector<TestPin<GCTestObject>> mainObjects;
    for (unsigned i = 0; i < 1000; ++i) {
        TestPin object = GCTestObject::create();
        EXPECT_EQ(gcCell(object.get())->heap(), &mainVM.heap);
        mainObjects.append(WTF::move(object));
    }
    EXPECT_TRUE(isMainThreadForGCAllocationFast());
    for (auto& thread : threads)
        thread->waitForCompletion();

#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
    for (unsigned i = 0; i < workerCount; ++i) {
        EXPECT_NE(workerTSDBases[i], 0u);
        EXPECT_NE(workerTSDBases[i], mainThreadTSDBaseForGCAllocation);
        for (unsigned j = i + 1; j < workerCount; ++j)
            EXPECT_NE(workerTSDBases[i], workerTSDBases[j]);
    }
#endif
    EXPECT_TRUE(isMainThreadForGCAllocationFast());
    TestPin last = GCTestObject::create();
    EXPECT_EQ(gcCell(last.get())->heap(), &mainVM.heap);
}

TEST(GCDOM, InlineAllocationPathWritesTheConstructCellHeader)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& info = GCTestObject::s_gcTypeInfo;
    TestPin first = GCTestObject::create();
    EXPECT_TRUE(info.hasTrivialConstructCell);
    EXPECT_NE(info.mainVMInertHeaderWord, 0u);
    EXPECT_NE(info.mainVMFreeList, nullptr);

    bool gcStress = JSC::Options::slowPathAllocsBetweenGCs();
    Vector<TestPin<GCTestObject>> objects;
    for (unsigned i = 0; i < 100; ++i) {
        TestPin object = GCTestObject::create(makeString("header"_s, i));
        if (!gcStress)
            EXPECT_EQ(gcCell(object.get())->cellState(), JSC::CellState::DefinitelyWhite);
        objects.append(WTF::move(object));
    }
    auto check = [&] {
        for (auto& object : objects) {
            auto* cell = gcCell(object.get());
            auto* structure = cell->structure();
            EXPECT_EQ(structure, info.mainVMInertStructure);
            EXPECT_EQ(cell->classInfo(), info.jsClassInfo);
            EXPECT_EQ(cell->type(), structure->typeInfo().type());
            EXPECT_EQ(cell->inlineTypeFlags(), structure->typeInfo().inlineTypeFlags());
            EXPECT_EQ(cell->indexingTypeAndMisc(), structure->indexingModeIncludingHistory());
            EXPECT_EQ(static_cast<JSC::JSObject*>(cell)->butterfly(), nullptr);
        }
    };
    check();
    clobberStack();
    collectAndSweep(vm);
    check();
    for (unsigned i = 0; i < objects.size(); ++i)
        EXPECT_EQ(objects[i]->name(), makeString("header"_s, i));
}

TEST(GCDOM, GCDestructorScopeOfMainAndOtherVMCells)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin object = GCTestObject::create();
    EXPECT_TRUE(isMainVMGCCell(gcCell(object.get())));
    EXPECT_FALSE(isInGCDestructor());
    unsigned baseReasons = mainThreadGCAllocationSlowPathReasons;

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        TestPinPtr<GCTestObject> otherObject;
        {
            GCDOMVMScope scope(*otherVM);
            otherObject = &GCTestObject::create();
        }
        EXPECT_FALSE(isMainVMGCCell(gcCell(*otherObject)));
        {
            GCSweepScope mainScope(gcCell(object.get()));
            EXPECT_EQ(mainVMGCDestructorScope.depth, 1u);
            EXPECT_EQ(mainVMGCDestructorScope.types[0], &GCTestObject::s_gcTypeInfo);
            EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, baseReasons + 1);
            EXPECT_TRUE(isInGCDestructor());
            bool otherThreadIsInGCDestructor = true;
            Thread::create("GCDOM not sweeping"_s, [&] {
                otherThreadIsInGCDestructor = isInGCDestructor();
            })->waitForCompletion();
            EXPECT_FALSE(otherThreadIsInGCDestructor);
            {
                GCSweepScope otherScope(gcCell(*otherObject));
                EXPECT_EQ(mainVMGCDestructorScope.depth, 1u);
                EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, baseReasons + 1);
                EXPECT_TRUE(isInGCDestructor());
            }
            EXPECT_TRUE(isInGCDestructor());
        }
        EXPECT_FALSE(isInGCDestructor());
        EXPECT_EQ(mainVMGCDestructorScope.depth, 0u);
        EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, baseReasons);
        {
            GCSweepScope otherScope(gcCell(*otherObject));
            EXPECT_TRUE(isInGCDestructor());
            EXPECT_EQ(mainVMGCDestructorScope.depth, 0u);
            EXPECT_EQ(mainThreadGCAllocationSlowPathReasons, baseReasons);
        }
        EXPECT_FALSE(isInGCDestructor());
        otherObject = nullptr;
        otherVM = nullptr;
    }
}

NEVER_INLINE static void allocateEventsForBenchmark(const AtomString& type, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        Event::create(type, Event::CanBubble::No, Event::IsCancelable::No);
}

NEVER_INLINE static void allocateTestObjectsForBenchmark(unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        GCTestObject::create();
}

#if USE(CF)
static Vector<WeakPtr<GCTestObject>>* stackResidueObjects;
static unsigned stackResidueObjectsAliveAtExit;
static unsigned stackResidueSurvivors;

NEVER_INLINE static void leaveStackResidue()
{
    stackResidueObjectsAliveAtExit = 0;
    for (auto& weakPtr : *stackResidueObjects)
        stackResidueObjectsAliveAtExit += !!weakPtr;
    volatile uintptr_t buffer[1024];
    size_t i = 0;
    for (auto& word : buffer)
        word = reinterpret_cast<uintptr_t>((*stackResidueObjects)[i++ % stackResidueObjects->size()].get());
}

NEVER_INLINE static void runCurrentRunLoopOnce(void (*callback)())
{
    CFRunLoopTimerContext context { 0, reinterpret_cast<void*>(callback), nullptr, nullptr, nullptr };
    RetainPtr timer = adoptCF(CFRunLoopTimerCreate(nullptr, CFAbsoluteTimeGetCurrent(), 0, 0, 0, [](CFRunLoopTimerRef, void* info) {
        reinterpret_cast<void (*)()>(info)();
        CFRunLoopStop(CFRunLoopGetCurrent());
    }, &context));
    CFRunLoopAddTimer(CFRunLoopGetCurrent(), timer.get(), kCFRunLoopDefaultMode);
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 5, false);
    CFRunLoopTimerInvalidate(timer.get());
}

TEST(GCDOM, RunLoopEntryClearsDeadStack)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);

    Vector<WeakPtr<GCTestObject>> weakPtrs;
    createWeaklyHeldObjects(weakPtrs, 16);
    clobberStack();
    stackResidueObjects = &weakPtrs;

    // __CFRunLoopRun() frame goes.
    RetainPtr exitObserver = adoptCF(CFRunLoopObserverCreate(nullptr, kCFRunLoopExit, false, 0, [](CFRunLoopObserverRef, CFRunLoopActivity, void*) {
        leaveStackResidue();
    }, nullptr));
    CFRunLoopAddObserver(CFRunLoopGetCurrent(), exitObserver.get(), kCFRunLoopDefaultMode);
    runCurrentRunLoopOnce([] { });
    CFRunLoopObserverInvalidate(exitObserver.get());

    EXPECT_EQ(stackResidueObjectsAliveAtExit, 16u);

    runCurrentRunLoopOnce([] {
        collectAndSweep(commonVM());
        stackResidueSurvivors = 0;
        for (auto& weakPtr : *stackResidueObjects)
            stackResidueSurvivors += !!weakPtr;
    });
    stackResidueObjects = nullptr;
    EXPECT_LE(stackResidueSurvivors, 1u);
}
#endif // USE(CF)

static_assert(!::allowCompactPointers<Node*>());
static_assert(!::allowCompactPointers<Document*>());
static_assert(!::allowCompactPointers<const Element*>());
static_assert(!::allowCompactPointers<Event*>());
static_assert(!::allowCompactPointers<TreeScope*>());
static_assert(!::allowCompactPointers<EventTarget*>());
static_assert(!::allowCompactPointers<ShadowRoot*>());
static_assert(!::allowCompactPointers<GCTestObject*>());
static_assert(!::allowCompactPointers<GCTestEventTarget*>());
#if ENABLE(VIDEO)
static_assert(!::allowCompactPointers<TrackBase*>());
static_assert(!::allowCompactPointers<MediaTrackBase*>());
static_assert(!::allowCompactPointers<TrackListBase*>());
static_assert(WTF::IsGCAllocatedOrMarked<TrackBase>);
static_assert(WTF::IsGCAllocatedOrMarked<MediaTrackBase>);
#endif

static_assert(WTF::IsGCAllocatedOrMarked<Node>);
static_assert(WTF::IsGCAllocatedOrMarked<Document>);
static_assert(WTF::IsGCAllocatedOrMarked<const Element>);
static_assert(WTF::IsGCAllocatedOrMarked<Event>);
static_assert(WTF::IsGCAllocatedOrMarked<TreeScope>);
static_assert(WTF::IsGCAllocatedOrMarked<GCObject>);
static_assert(WTF::IsGCAllocatedOrMarked<GCTestObject>);
static_assert(WTF::IsGCAllocatedOrMarked<GCTestEventTarget>);

template<typename T>
concept HasArrowOperator = requires {
    std::declval<T&>().operator->();
};
template<typename T>
concept HasDereferenceOperator = requires {
    *std::declval<T&>();
};
template<typename T>
concept HasRvalueSpanMethod = requires {
    std::declval<T>().span();
};
template<typename T>
concept HasRvalueContainerMethod = requires {
    std::declval<T>().container();
};

static_assert(!HasArrowOperator<GCWeak<Node, WeakPtrImplWithEventTargetData>>);
static_assert(!HasDereferenceOperator<GCWeak<Node, WeakPtrImplWithEventTargetData>>);
static_assert(!std::convertible_to<GCWeak<Node, WeakPtrImplWithEventTargetData>, Node*>);
static_assert(!HasArrowOperator<GCWeakMember<Node>>);
static_assert(!HasDereferenceOperator<GCWeakMember<Node>>);
static_assert(!std::convertible_to<GCWeakMember<Node>, Node*>);

static_assert(sizeof(GCWeakMember<Node>) == sizeof(uintptr_t));
static_assert(sizeof(GCWeakMember<GCTestObject>) == sizeof(uintptr_t));

static_assert(!std::convertible_to<GCOwnedRefScope<Node, int>&&, int&>);
static_assert(!std::convertible_to<GCOwnedPtrScope<Node, int>&&, int*>);
static_assert(!HasRvalueSpanMethod<GCOwnedSpan<Node, int>>);
static_assert(!HasRvalueContainerMethod<GCOwnedRange<Node, Vector<int>>>);

NEVER_INLINE static void mayCollect(JSC::VM& vm)
{
    clobberStack();
    collectAndSweep(vm);
}

#define OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(call) do { \
        uintptr_t r0 = 0, r1 = 1, r2 = 2, r3 = 3, r4 = 4, r5 = 5, r6 = 6, r7 = 7, r8 = 8, r9 = 9, r10 = 10, r11 = 11; \
        asm volatile("" : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r7), "+r"(r8), "+r"(r9), "+r"(r10), "+r"(r11)); \
        call; \
        asm volatile("" : : "r"(r0), "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r6), "r"(r7), "r"(r8), "r"(r9), "r"(r10), "r"(r11)); \
    } while (0)

NEVER_INLINE static const void* createMarkedBlockAlignedObjectAndReturnInlineField(GCWeak<GCTestObject>& weak)
{
    TestPin object = GCTestAlignedObject::create();
    auto* cell = gcCell(object.get());
    EXPECT_FALSE(JSC::PreciseAllocation::isPreciseAllocation(cell));
    const void* fieldPtr = object->alignedMember();
    auto cellAddress = std::bit_cast<uintptr_t>(cell);
    auto fieldAddress = std::bit_cast<uintptr_t>(fieldPtr);
    EXPECT_GT(fieldAddress, cellAddress + 16);
    EXPECT_LT(fieldAddress, cellAddress + JSC::MarkedBlock::blockFor(cell)->cellSize());
    weak = object.get();
    return fieldPtr;
}

NEVER_INLINE static const char* createMarkedBlockAlignedObjectAndReturnUnalignedInteriorPointer(GCWeak<GCTestObject>& weak)
{
    TestPin object = GCTestAlignedObject::create();
    auto* cell = gcCell(object.get());
    EXPECT_FALSE(JSC::PreciseAllocation::isPreciseAllocation(cell));
    const char* unalignedPtr = static_cast<const char*>(object->alignedMember()) + 1;
    EXPECT_NE(std::bit_cast<uintptr_t>(unalignedPtr) % alignof(void*), 0u);
    weak = object.get();
    return unalignedPtr;
}

NEVER_INLINE static const char* createMarkedBlockTestObjectAndReturnUnalignedNamePointer(GCWeak<GCTestObject>& weak)
{
    TestPin object = GCTestObject::create("interior"_s);
    auto* cell = gcCell(object.get());
    EXPECT_FALSE(JSC::PreciseAllocation::isPreciseAllocation(cell));
    const char* unalignedPtr = reinterpret_cast<const char*>(&object->name()) + 3;
    auto cellAddress = std::bit_cast<uintptr_t>(cell);
    auto ptrAddress = std::bit_cast<uintptr_t>(unalignedPtr);
    EXPECT_GT(ptrAddress, cellAddress + 16);
    EXPECT_LT(ptrAddress, cellAddress + JSC::MarkedBlock::blockFor(cell)->cellSize());
    EXPECT_NE(ptrAddress % alignof(void*), 0u);
    weak = object.get();
    return unalignedPtr;
}

TEST(GCDOM, ConservativeScanMarksInlineFieldPointer)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);

    Vector<TestPin<GCTestObject>> lowerTierExhaust;
    for (unsigned i = 0; i < JSC::JSCell::numberOfLowerTierPreciseCells + 4; ++i)
        lowerTierExhaust.append(GCTestObject::create());

    {
        GCWeak<GCTestObject> weak;
        const void* fieldPtr = createMarkedBlockAlignedObjectAndReturnInlineField(weak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        auto* alive = weak.get();
        ASSERT_NE(alive, nullptr);
        EXPECT_EQ(static_cast<GCTestAlignedObject*>(alive)->alignedMember(), fieldPtr);
        gcKeepAliveHere(fieldPtr);
    }

    {
        GCWeak<GCTestObject> weak;
        const char* unalignedPtr = createMarkedBlockAlignedObjectAndReturnUnalignedInteriorPointer(weak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        auto* alive = weak.get();
        ASSERT_NE(alive, nullptr);
        EXPECT_EQ(static_cast<const char*>(static_cast<GCTestAlignedObject*>(alive)->alignedMember()) + 1, unalignedPtr);
        gcKeepAliveHere(unalignedPtr);
    }

    {
        GCWeak<GCTestObject> weak;
        const char* unalignedPtr = createMarkedBlockTestObjectAndReturnUnalignedNamePointer(weak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        auto* alive = weak.get();
        ASSERT_NE(alive, nullptr);
        EXPECT_EQ(alive->name(), "interior"_s);
        EXPECT_EQ(reinterpret_cast<const char*>(&alive->name()) + 3, unalignedPtr);
        gcKeepAliveHere(unalignedPtr);
    }
}

NEVER_INLINE static TreeScope* createUnpinnedShadowRootAndReturnTreeScope(Document& document, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& host = HTMLDivElement::create(document);
    auto& shadowRoot = host.ensureUserAgentShadowRoot();
    TreeScope* treeScope = &shadowRoot;
    EXPECT_GT(std::bit_cast<uintptr_t>(treeScope), std::bit_cast<uintptr_t>(static_cast<Node*>(&shadowRoot)));
    weak = shadowRoot;
    return treeScope;
}

NEVER_INLINE static TreeScope* createUnpinnedDocumentAndReturnTreeScope(Settings& settings, GCWeak<Document, WeakPtrImplWithEventTargetData>& weak)
{
    auto& document = Document::create(settings, aboutBlankURL());
    TreeScope* treeScope = &document;
    EXPECT_GT(std::bit_cast<uintptr_t>(treeScope), std::bit_cast<uintptr_t>(static_cast<Node*>(&document)));
    weak = document;
    return treeScope;
}

NEVER_INLINE static EventTarget* createUnpinnedElementAndReturnEventTarget(Document& document, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& element = HTMLDivElement::create(document);
    weak = element;
    return &element;
}

NEVER_INLINE static void createUnpinnedDetachedShadowRoots(Document& document, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& host = HTMLDivElement::create(document);
        auto& shadowRoot = host.ensureUserAgentShadowRoot();
        weaks.append(shadowRoot);
    }
}

TEST(GCDOM, ConservativeScanMarksBaseSubobjectPointer)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    Ref settings = Settings::create(nullptr);
    collectAndSweep(vm);

    {
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> detachedWeaks;
        createUnpinnedDetachedShadowRoots(document, detachedWeaks, 20);
        clobberStack();
        collectAndSweep(vm);
        unsigned survivors = 0;
        for (auto& weak : detachedWeaks)
            survivors += static_cast<bool>(weak);
        EXPECT_LE(survivors, conservativeSlack);
    }

    {
        GCWeak<Node, WeakPtrImplWithEventTargetData> weak;
        TreeScope* treeScope = createUnpinnedShadowRootAndReturnTreeScope(document, weak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        auto* alive = weak.get();
        ASSERT_NE(alive, nullptr);
        EXPECT_EQ(&treeScope->rootNode(), alive);
        gcKeepAliveHere(treeScope);
    }

    {
        GCWeak<Document, WeakPtrImplWithEventTargetData> weak;
        TreeScope* treeScope = createUnpinnedDocumentAndReturnTreeScope(settings, weak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        auto* alive = weak.get();
        ASSERT_NE(alive, nullptr);
        EXPECT_EQ(static_cast<TreeScope*>(alive), treeScope);
        gcKeepAliveHere(treeScope);
    }

    {
        GCWeak<Node, WeakPtrImplWithEventTargetData> weak;
        EventTarget* eventTarget = createUnpinnedElementAndReturnEventTarget(document, weak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        auto* alive = weak.get();
        ASSERT_NE(alive, nullptr);
        EXPECT_EQ(static_cast<EventTarget*>(alive), eventTarget);
        gcKeepAliveHere(eventTarget);
    }
}

NEVER_INLINE static std::optional<Node*> createUnpinnedNodeInOptional(Document& document, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& element = HTMLDivElement::create(document);
    weak = element;
    return std::optional<Node*>(&element);
}

NEVER_INLINE static Variant<int, Node*> createUnpinnedNodeInVariant(Document& document, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& element = HTMLDivElement::create(document);
    weak = element;
    return Variant<int, Node*>(&element);
}

NEVER_INLINE static void verifyOptionalAndVariantKeepAliveThenClear(Document& document, JSC::VM& vm, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& clearedWeaks)
{
    for (unsigned i = 0; i < 10; ++i) {
        GCWeak<Node, WeakPtrImplWithEventTargetData> optWeak;
        std::optional<Node*> maybeNode = createUnpinnedNodeInOptional(document, optWeak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        ASSERT_TRUE(maybeNode.has_value());
        ASSERT_TRUE(optWeak);
        EXPECT_EQ(optWeak.get(), *maybeNode);
        maybeNode = std::nullopt;
        clearedWeaks.append(WTF::move(optWeak));

        GCWeak<Node, WeakPtrImplWithEventTargetData> varWeak;
        Variant<int, Node*> variantNode = createUnpinnedNodeInVariant(document, varWeak);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        ASSERT_TRUE(std::holds_alternative<Node*>(variantNode));
        ASSERT_TRUE(varWeak);
        EXPECT_EQ(varWeak.get(), std::get<Node*>(variantNode));
        variantNode = 42;
        clearedWeaks.append(WTF::move(varWeak));
    }
}

TEST(GCDOM, ConservativeScanMarksOptionalAndVariant)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    collectAndSweep(vm);

    Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> clearedWeaks;
    verifyOptionalAndVariantKeepAliveThenClear(document, vm, clearedWeaks);

    clobberStack();
    collectAndSweep(vm);
    unsigned survivors = 0;
    for (auto& weak : clearedWeaks)
        survivors += static_cast<bool>(weak);
    EXPECT_LE(survivors, conservativeSlack);
}

NEVER_INLINE static void appendUnpinnedNodesToRootedVector(Document& document, GCRootedVector<Node*, 2>& vector, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weaks.append(node);
        vector.append(&node);
    }
}

NEVER_INLINE static void insertUnpinnedNodesIntoRootedHashSet(Document& document, GCRootedHashSet<Node*>& set, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weaks.append(node);
        set.add(&node);
    }
}

NEVER_INLINE static void insertUnpinnedNodesIntoRootedHashMaps(Document& document, GCRootedHashMap<int, Node*>& intToNode, GCRootedHashMap<Node*, unsigned>& nodeToUint, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& valueNode = HTMLDivElement::create(document);
        weaks.append(valueNode);
        intToNode.set(static_cast<int>(i + 1), &valueNode);

        auto& keyNode = HTMLDivElement::create(document);
        weaks.append(keyNode);
        nodeToUint.set(&keyNode, i + 100);
    }
}

NEVER_INLINE static void appendUnpinnedNodesToRootedDeque(Document& document, GCRootedDeque<Node*, 2>& deque, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weaks.append(node);
        deque.append(&node);
    }
}

TEST(GCDOM, GCRootedContainersMarkOutOfLineBuffers)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);

    {
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> weaks;
        {
            GCRootedVector<Node*, 2> vector;
            appendUnpinnedNodesToRootedVector(document, vector, weaks, 2);
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            for (unsigned i = 0; i < 2; ++i) {
                ASSERT_TRUE(weaks[i]);
                EXPECT_EQ(weaks[i].get(), vector[i]);
            }

            appendUnpinnedNodesToRootedVector(document, vector, weaks, 48);
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 1u);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            ASSERT_EQ(vector.size(), 50u);
            for (unsigned i = 0; i < 50; ++i) {
                ASSERT_TRUE(weaks[i]);
                EXPECT_EQ(weaks[i].get(), vector[i]);
            }
        }
        EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
        clobberStack();
        collectAndSweep(vm);
        unsigned survivors = 0;
        for (auto& weak : weaks)
            survivors += static_cast<bool>(weak);
        EXPECT_LE(survivors, conservativeSlack + 2);
    }

    {
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> weaks;
        {
            GCRootedHashSet<Node*> set;
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
            insertUnpinnedNodesIntoRootedHashSet(document, set, weaks, 50);
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 1u);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            EXPECT_EQ(set.size(), 50u);
            for (auto& weak : weaks) {
                auto* node = weak.get();
                ASSERT_NE(node, nullptr);
                EXPECT_TRUE(set.contains(node));
            }
        }
        EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
        clobberStack();
        collectAndSweep(vm);
        unsigned survivors = 0;
        for (auto& weak : weaks)
            survivors += static_cast<bool>(weak);
        EXPECT_LE(survivors, conservativeSlack);
    }

    {
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> weaks;
        {
            GCRootedHashMap<int, Node*> intToNode;
            GCRootedHashMap<Node*, unsigned> nodeToUint;
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
            insertUnpinnedNodesIntoRootedHashMaps(document, intToNode, nodeToUint, weaks, 50);
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 2u);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            EXPECT_EQ(intToNode.size(), 50u);
            EXPECT_EQ(nodeToUint.size(), 50u);
            for (unsigned i = 0; i < 50; ++i) {
                auto* valueNode = weaks[2 * i].get();
                ASSERT_NE(valueNode, nullptr);
                EXPECT_EQ(intToNode.get(static_cast<int>(i + 1)), valueNode);

                auto* keyNode = weaks[2 * i + 1].get();
                ASSERT_NE(keyNode, nullptr);
                EXPECT_EQ(nodeToUint.get(keyNode), i + 100);
            }
        }
        EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
        clobberStack();
        collectAndSweep(vm);
        unsigned survivors = 0;
        for (auto& weak : weaks)
            survivors += static_cast<bool>(weak);
        EXPECT_LE(survivors, conservativeSlack);
    }

    {
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> weaks;
        {
            GCRootedDeque<Node*, 2> deque;
            appendUnpinnedNodesToRootedDeque(document, deque, weaks, 1);
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            ASSERT_TRUE(weaks[0]);
            EXPECT_EQ(deque.first(), weaks[0].get());

            appendUnpinnedNodesToRootedDeque(document, deque, weaks, 49);
            EXPECT_EQ(heap.rootedBufferCountForTesting(), 1u);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            EXPECT_EQ(deque.size(), 50u);
            unsigned index = 0;
            for (auto* node : deque) {
                ASSERT_TRUE(weaks[index]);
                EXPECT_EQ(node, weaks[index].get());
                ++index;
            }
        }
        EXPECT_EQ(heap.rootedBufferCountForTesting(), 0u);
        clobberStack();
        collectAndSweep(vm);
        unsigned survivors = 0;
        for (auto& weak : weaks)
            survivors += static_cast<bool>(weak);
        EXPECT_LE(survivors, conservativeSlack + 2);
    }
}

NEVER_INLINE static char* createUnpinnedMarkedBlockObjectAndReturnOnePastEnd(GCWeak<GCTestObject>& weak)
{
    TestPin object = GCTestObject::create();
    auto* cell = gcCell(object.get());
    EXPECT_FALSE(JSC::PreciseAllocation::isPreciseAllocation(cell));
    weak = object.get();
    return reinterpret_cast<char*>(cell) + JSC::MarkedBlock::blockFor(cell)->cellSize();
}

NEVER_INLINE static bool isMarkedBlockObjectKeptAliveByOnePastEnd(JSC::VM& vm)
{
    GCWeak<GCTestObject> weak;
    char* onePastEnd = createUnpinnedMarkedBlockObjectAndReturnOnePastEnd(weak);
    OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
    bool alive = static_cast<bool>(weak);
    gcKeepAliveHere(onePastEnd);
    return alive;
}

NEVER_INLINE static char* createUnpinnedPreciseAllocationAndReturnOnePastEnd(GCWeak<GCTestObject>& weak)
{
    TestPin object = GCTestObject::create();
    auto* cell = gcCell(object.get());
    EXPECT_TRUE(JSC::PreciseAllocation::isPreciseAllocation(cell));
    weak = object.get();
    return reinterpret_cast<char*>(cell) + JSC::PreciseAllocation::fromCell(cell)->cellSize();
}

TEST(GCDOM, ConservativeScanDoesNotMarkMarkedBlockOnePastTheEnd)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);

    Vector<TestPin<GCTestObject>> lowerTierExhaust;
    for (unsigned i = 0; i < JSC::JSCell::numberOfLowerTierPreciseCells + 4; ++i)
        lowerTierExhaust.append(GCTestObject::create());

    constexpr unsigned trials = 20;
    unsigned survivors = 0;
    for (unsigned i = 0; i < trials; ++i)
        survivors += isMarkedBlockObjectKeptAliveByOnePastEnd(vm);
    EXPECT_LE(survivors, conservativeSlack);

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        {
            GCDOMVMScope scope(*otherVM);
            GCWeak<GCTestObject> weak;
            char* onePastEnd = createUnpinnedPreciseAllocationAndReturnOnePastEnd(weak);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(*otherVM));
            auto* alive = weak.get();
            ASSERT_NE(alive, nullptr);
            gcKeepAliveHere(onePastEnd);
        }
        clobberStack();
        collectAndSweep(*otherVM);
        otherVM = nullptr;
    }
}

NEVER_INLINE static bool elementStaysAliveWhileIteratingAttributes(Document& document, JSC::VM& vm)
{
    auto& element = HTMLDivElement::create(document);
    GCWeak<Node, WeakPtrImplWithEventTargetData> weak = element;
    element.setAttributeWithoutSynchronization(HTMLNames::idAttr, "a"_s);
    element.setAttributeWithoutSynchronization(HTMLNames::titleAttr, "bb"_s);

    bool alive = true;
    unsigned length = 0;
    for (auto& attribute : element.attributes()) {
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        auto* liveElement = weak.get();
        alive = alive && liveElement;
        if (!alive)
            break;
        length += attribute.value().length();
    }
    return alive && length == 3;
}

NEVER_INLINE static GCOwnedDataScope<Node, int> makeOwnedRefScope(Document& document, int& storage, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& node = HTMLDivElement::create(document);
    weak = node;
    return { node, storage };
}

NEVER_INLINE static GCOwnedPtrScope<Node, int> makeOwnedPtrScope(Document& document, int* storage, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& node = HTMLDivElement::create(document);
    weak = node;
    return { node, storage };
}

NEVER_INLINE static GCOwnedSpan<Node, int> makeOwnedSpan(Document& document, std::span<int> storage, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& node = HTMLDivElement::create(document);
    weak = node;
    return { node, storage };
}

NEVER_INLINE static GCOwnedRange<Node, Vector<int>> makeOwnedRange(Document& document, Vector<int>& storage, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& node = HTMLDivElement::create(document);
    weak = node;
    return { node, storage };
}

NEVER_INLINE static Document& createUnpinnedDocument(Settings& settings, GCWeak<Document, WeakPtrImplWithEventTargetData>& weak)
{
    auto& doc = Document::create(settings, aboutBlankURL());
    weak = doc;
    return doc;
}

NEVER_INLINE static bool documentStaysAliveAcrossInDocumentShadowRootsRange(Settings& settings, JSC::VM& vm)
{
    GCWeak<Document, WeakPtrImplWithEventTargetData> docWeak;
    auto shadowRoots = createUnpinnedDocument(settings, docWeak).inDocumentShadowRoots();
    EXPECT_TRUE(shadowRoots.computeIsEmpty());
    OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
    auto* aliveDoc = docWeak.get();
    return !!aliveDoc;
}

TEST(GCDOM, GCOwnedDataScopeKeepsOwnerAliveAcrossGC)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    Ref settings = Settings::create(nullptr);
    collectAndSweep(vm);

    EXPECT_TRUE(elementStaysAliveWhileIteratingAttributes(document, vm));

    {
        int storage = 42;
        GCWeak<Node, WeakPtrImplWithEventTargetData> weak;
        {
            auto scope = makeOwnedRefScope(document, storage, weak);
            EXPECT_EQ(*scope, 42);
            EXPECT_EQ(scope.get(), 42);
            EXPECT_EQ(scope.ptr(), &storage);
            int& ref = scope;
            EXPECT_EQ(&ref, &storage);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            auto* alive = weak.get();
            ASSERT_NE(alive, nullptr);
        }
    }

    {
        int storage = 7;
        GCWeak<Node, WeakPtrImplWithEventTargetData> weak;
        {
            auto scope = makeOwnedPtrScope(document, &storage, weak);
            EXPECT_TRUE(static_cast<bool>(scope));
            EXPECT_FALSE(!scope);
            EXPECT_EQ(*scope, 7);
            EXPECT_EQ(scope.get(), &storage);
            int* ptr = scope;
            EXPECT_EQ(ptr, &storage);
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            auto* alive = weak.get();
            ASSERT_NE(alive, nullptr);
        }

        GCWeak<Node, WeakPtrImplWithEventTargetData> nullWeak;
        auto nullScope = makeOwnedPtrScope(document, nullptr, nullWeak);
        EXPECT_FALSE(static_cast<bool>(nullScope));
        EXPECT_TRUE(!nullScope);
        EXPECT_EQ(nullScope.get(), nullptr);
        EXPECT_EQ(nullScope.owner(), nullptr);
    }

    {
        std::array<int, 3> storage { 10, 20, 30 };
        GCWeak<Node, WeakPtrImplWithEventTargetData> weak;
        {
            auto spanScope = makeOwnedSpan(document, std::span { storage }, weak);
            EXPECT_EQ(spanScope.size(), 3u);
            EXPECT_FALSE(spanScope.empty());
            EXPECT_FALSE(spanScope.isEmpty());
            EXPECT_EQ(spanScope.front(), 10);
            EXPECT_EQ(spanScope.back(), 30);
            EXPECT_EQ(spanScope[1], 20);
            EXPECT_EQ(spanScope.span().data(), storage.data());
            int sum = 0;
            for (int value : spanScope.subspan(1)) {
                OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
                auto* alive = weak.get();
                ASSERT_NE(alive, nullptr);
                sum += value;
            }
            EXPECT_EQ(sum, 50);
        }
    }

    {
        Vector<int> storage { 1, 2, 3 };
        GCWeak<Node, WeakPtrImplWithEventTargetData> weak;
        int sum = 0;
        for (int value : makeOwnedRange(document, storage, weak)) {
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            auto* alive = weak.get();
            ASSERT_NE(alive, nullptr);
            sum += value;
        }
        EXPECT_EQ(sum, 6);

        EXPECT_TRUE(documentStaysAliveAcrossInDocumentShadowRootsRange(settings, vm));
    }
}

class GCWeakMemberTestObject final : public GCObjectAndCanMakeWeakPtr<GCWeakMemberTestObject> {
public:
    using GCRootType = GCWeakMemberTestObject;
    using GCSelfType = GCWeakMemberTestObject;
    static constexpr bool allowCompactPointers = false;
    static const GCTypeInfo s_gcTypeInfo;

    ALWAYS_INLINE void* operator new(size_t size)
    {
        RELEASE_ASSERT(size == sizeof(GCSelfType));
        return WebCore::allocateGCObject(size, s_gcTypeInfo);
    }
    void* operator new(size_t, void*) = delete;
    [[noreturn]] void operator delete(void*) { RELEASE_ASSERT_NOT_REACHED(); }

    static GCWeakMemberTestObject& create()
    {
        return *new GCWeakMemberTestObject;
    }

    ~GCWeakMemberTestObject() = default;

    Node* weakNode() const { return m_weakNode.get(); }
    GCPersistent<Node> lockWeakNode() const { return GCPersistent<Node> { m_weakNode.get() }; }
    bool hasWeakNode() const { return static_cast<bool>(m_weakNode); }
    void setWeakNode(Node* node) { m_weakNode.set(*this, node); }
    void clearWeakNode() { m_weakNode.clear(); }

    GCTestObject* weakObject() const { return m_weakObject.get(); }
    GCPersistent<GCTestObject> lockWeakObject() const { return GCPersistent<GCTestObject> { m_weakObject.get() }; }
    void setWeakObject(GCTestObject* object) { m_weakObject.set(*this, object); }
    void clearWeakObject() { m_weakObject.clear(); }

    template<typename Visitor> void visitGCMembers(Visitor&) const { }

    bool reconcileGCWeakMembers(JSC::Heap& heap)
    {
        bool hasLive = false;
        hasLive |= m_weakNode.reconcileAtGCEnd(heap);
        hasLive |= m_weakObject.reconcileAtGCEnd(heap);
        return hasLive;
    }

private:
    GCWeakMemberTestObject()
    {
        didConstructUnpinnedGCRoot(this);
    }

    GCWeakMember<Node> m_weakNode;
    GCWeakMember<GCTestObject> m_weakObject;
};

using GCWeakMemberTestWeakOps = GCWeakPtrDetail::Operations<GCWeakMemberTestObject, GCWeakPtrBaseList<GCWeakMemberTestObject::GCPrimaryWeakPtrBase>>;

const GCTypeInfo GCWeakMemberTestObject::s_gcTypeInfo {
    .name = "GCWeakMemberTestObject"_s,
    .objectSize = sizeof(GCWeakMemberTestObject),
    .cellSize = static_cast<unsigned>(roundUpToMultipleOf<16>(16 + sizeof(GCWeakMemberTestObject))),
    .jsClassInfo = GCTestObject::s_gcTypeInfo.jsClassInfo,
    .createInertStructure = GCTestObject::s_gcTypeInfo.createInertStructure,
    .exposedStructure = GCTestObject::s_gcTypeInfo.exposedStructure,
    .constructJSCell = GCTestObject::s_gcTypeInfo.constructJSCell,
    .createOutOfLineWrapper = GCTestObject::s_gcTypeInfo.createOutOfLineWrapper,
    .visitSlot = [](void* object, JSC::SlotVisitor& visitor) { static_cast<const GCWeakMemberTestObject*>(object)->visitGCMembers(visitor); },
    .visitAbstract = [](void* object, JSC::AbstractSlotVisitor& visitor) { static_cast<const GCWeakMemberTestObject*>(object)->visitGCMembers(visitor); },
    .isReachableFromOpaqueRoots = nullptr,
    .clearAllWeakPointers = [](void* object) { GCWeakMemberTestWeakOps::clearAll(*static_cast<const GCWeakMemberTestObject*>(object)); },
    .reconcileWeakMembers = [](void* object, JSC::Heap& heap) { return static_cast<GCWeakMemberTestObject*>(object)->reconcileGCWeakMembers(heap); },
    .ownsWeakPtrFactory = [](const void* object, const void* factory) { return GCWeakMemberTestWeakOps::owns(*static_cast<const GCWeakMemberTestObject*>(object), factory); },
    .weakListedAtConstruction = false,
    .hasTrivialConstructCell = GCTestObject::s_gcTypeInfo.hasTrivialConstructCell,
    .hasPendingActivity = nullptr,
    .numberOfLowerTierPreciseCells = JSC::JSCell::numberOfLowerTierPreciseCells,
    .asEventTarget = nullptr,
    .destroy = &destroyGCObject<GCWeakMemberTestObject>,
    .asGCObject = [](const void* object) -> const GCObject& { return *static_cast<const GCWeakMemberTestObject*>(object); },
};

NEVER_INLINE static void createUnpinnedNodesForGCWeak(Document& document, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weaks.append(node);
    }
}

NEVER_INLINE static void populateGCWeakContainers(Document& document, GCWeakHashSet<Node, WeakPtrImplWithEventTargetData>& weakSet, GCWeakHashMap<Node, unsigned, WeakPtrImplWithEventTargetData>& weakMap, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weakSet.add(node);
        weakMap.set(node, i + 1);
    }
}

NEVER_INLINE static void createPersistentNodes(Document& document, Vector<GCPersistent<Node>>& persistents, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weaks.append(node);
        persistents.append(&node);
    }
}

NEVER_INLINE static void createPinnedNodesForGCWeak(Document& document, Vector<TestPin<Node>>& pins, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin node = HTMLDivElement::create(document);
        weaks.append(node);
        pins.append(WTF::move(node));
    }
}

NEVER_INLINE static void createPromotedTargetsForWeakMemberOwners(Vector<TestPin<GCTestObject>>& targets, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        targets.append(GCTestObject::create(makeString("old-target"_s, i)));
}

NEVER_INLINE static void assignUnpinnedYoungTargetsToWeakMemberOwners(Document& document, Vector<TestPin<GCWeakMemberTestObject>>& owners)
{
    for (auto& owner : owners) {
        auto& node = HTMLDivElement::create(document);
        owner->setWeakNode(&node);
    }
}

NEVER_INLINE static void createUnpinnedWeakMemberOwnersPointingToLiveTarget(GCTestObject& liveTarget, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin owner = GCWeakMemberTestObject::create();
        owner->setWeakObject(&liveTarget);
    }
}

TEST(GCDOM, GCWeakGCWeakMemberAndGCPersistentSemantics)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    {
        GCWeak<Node, WeakPtrImplWithEventTargetData> empty;
        EXPECT_TRUE(empty.isNull());
        EXPECT_TRUE(!empty);
        EXPECT_FALSE(static_cast<bool>(empty));
        EXPECT_EQ(empty.get(), nullptr);

        {
            GCWeak<Node, WeakPtrImplWithEventTargetData> weak;
            GCPersistent<Node> locked;
            {
                auto& div = HTMLDivElement::create(document);
                GCWeak<Element, WeakPtrImplWithEventTargetData> elemWeak = div;
                weak = elemWeak;
                EXPECT_FALSE(weak.isNull());
                EXPECT_TRUE(static_cast<bool>(weak));
                EXPECT_EQ(weak.get(), &div);
                EXPECT_EQ(weak.unsafeGetForGCThread(), &div);
                locked = weak.get();
                ASSERT_NE(locked.get(), nullptr);
            }
            OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
            EXPECT_EQ(weak.get(), locked.get());
            weak.clear();
            EXPECT_TRUE(weak.isNull());
            EXPECT_EQ(weak.get(), nullptr);
        }

        TestPin pinned = HTMLDivElement::create(document);
        GCWeak<Node, WeakPtrImplWithEventTargetData> weakToPinned = pinned.get();
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> edenWeaks;
        createUnpinnedNodesForGCWeak(document, edenWeaks, 50);
        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        unsigned clearedEden = 0;
        for (auto& weak : edenWeaks) {
            if (weak.isNull()) {
                EXPECT_FALSE(static_cast<bool>(weak));
                EXPECT_EQ(weak.get(), nullptr);
                ++clearedEden;
            }
        }
        EXPECT_GE(clearedEden, 50 - conservativeSlack);
        EXPECT_EQ(weakToPinned.get(), pinned.ptr());
        collectAndSweep(vm);

        Vector<TestPin<Node>> promotedPins;
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> fullWeaks;
        createPinnedNodesForGCWeak(document, promotedPins, fullWeaks, 50);
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        promotedPins.clear();
        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
        unsigned clearedFull = 0;
        for (auto& weak : fullWeaks)
            clearedFull += weak.isNull();
        EXPECT_GE(clearedFull, 50 - conservativeSlack);
        EXPECT_EQ(weakToPinned.get(), pinned.ptr());
        collectAndSweep(vm);

        GCWeakHashSet<Node, WeakPtrImplWithEventTargetData> weakSet;
        GCWeakHashMap<Node, unsigned, WeakPtrImplWithEventTargetData> weakMap;
        weakSet.add(pinned.get());
        weakMap.set(pinned.get(), 999u);
        populateGCWeakContainers(document, weakSet, weakMap, 30);
        clobberStack();
        collectAndSweep(vm);
        weakSet.removeWeakNullEntries();
        weakMap.removeWeakNullEntries();
        EXPECT_TRUE(weakSet.contains(pinned.get()));
        EXPECT_LE(weakSet.computeSize(), 1u + conservativeSlack);
        EXPECT_FALSE(weakSet.computeIsEmpty());
        EXPECT_EQ(weakMap.get(pinned.ptr()), 999u);
        EXPECT_LE(weakMap.computeSize(), 1u + conservativeSlack);
        EXPECT_FALSE(weakMap.computeIsEmpty());

        bool sawPinnedInSet = false;
        for (const auto& entry : weakSet) {
            if (entry.get() == pinned.ptr())
                sawPinnedInSet = true;
        }
        EXPECT_TRUE(sawPinnedInSet);

        bool sawPinnedInMap = false;
        for (auto entry : weakMap) {
            if (entry.key.get() == pinned.ptr() && entry.value == 999u)
                sawPinnedInMap = true;
        }
        EXPECT_TRUE(sawPinnedInMap);
    }

    {
        size_t persistentBase = heap.livePersistentCount();
        GCPersistent<Node> empty;
        EXPECT_FALSE(static_cast<bool>(empty));
        EXPECT_TRUE(!empty);
        EXPECT_EQ(empty.get(), nullptr);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        Vector<GCPersistent<Node>> persistents;
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> weaks;
        createPersistentNodes(document, persistents, weaks, 30);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 30);
        OCCUPY_CALLEE_SAVED_REGISTERS_ACROSS(mayCollect(vm));
        for (unsigned i = 0; i < 30; ++i) {
            ASSERT_TRUE(persistents[i]);
            EXPECT_EQ(persistents[i].get(), weaks[i].get());
        }
        {
            GCPersistent<Node> extra { persistents[0] };
            EXPECT_EQ(extra.get(), persistents[0].get());
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 31);
        }
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 30);

        {
            GCPersistent<HTMLDivElement> divPersistent { &HTMLDivElement::create(document) };
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 31);
            GCPersistent<Node> basePersistent { divPersistent };
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 32);
            EXPECT_EQ(basePersistent.get(), divPersistent.get());
            basePersistent.clear();
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 31);
            EXPECT_EQ(basePersistent.get(), nullptr);
        }
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 30);

        persistents[0].clear();
        EXPECT_EQ(persistents[0].get(), nullptr);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 29);
        persistents.clear();
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
        clobberStack();
        collectAndSweep(vm);
        unsigned cleared = 0;
        for (auto& weak : weaks)
            cleared += weak.isNull();
        EXPECT_GE(cleared, 30 - conservativeSlack);
    }

    {
        collectAndSweep(vm);
        size_t ownerListBase = heap.weakMemberOwnerListSizeForTesting();

        TestPin liveTarget = GCTestObject::create("live-weak-member-target"_s);
        Vector<TestPin<GCWeakMemberTestObject>> owners;
        for (unsigned i = 0; i < 20; ++i)
            owners.append(GCWeakMemberTestObject::create());

        collectAndSweep(vm);

        {
            size_t beforeWrite = heap.weakMemberOwnerListSizeForTesting();
            owners[0]->setWeakObject(liveTarget.ptr());
            size_t afterFirstWrite = heap.weakMemberOwnerListSizeForTesting();
            owners[0]->setWeakObject(liveTarget.ptr());
            EXPECT_EQ(afterFirstWrite, beforeWrite + 1);
            EXPECT_EQ(heap.weakMemberOwnerListSizeForTesting(), afterFirstWrite);
        }

        for (auto& owner : owners)
            owner->setWeakObject(liveTarget.ptr());
        assignUnpinnedYoungTargetsToWeakMemberOwners(document, owners);
        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);

        unsigned clearedEdenNodes = 0;
        for (auto& owner : owners) {
            if (!owner->weakNode()) {
                EXPECT_FALSE(owner->hasWeakNode());
                EXPECT_EQ(owner->lockWeakNode(), nullptr);
                ++clearedEdenNodes;
            }
            EXPECT_EQ(owner->weakObject(), liveTarget.ptr());
        }
        EXPECT_GE(clearedEdenNodes, 20 - conservativeSlack);
        EXPECT_GE(heap.weakMemberOwnerListSizeForTesting(), ownerListBase + 20);
        collectAndSweep(vm);

        Vector<TestPin<GCTestObject>> oldTargets;
        createPromotedTargetsForWeakMemberOwners(oldTargets, 20);
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        for (unsigned i = 0; i < 20; ++i) {
            owners[i]->clearWeakNode();
            owners[i]->setWeakObject(oldTargets[i].ptr());
        }
        EXPECT_EQ(owners[0]->lockWeakObject().get(), oldTargets[0].ptr());
        oldTargets.clear();
        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);

        unsigned clearedFullObjects = 0;
        for (auto& owner : owners) {
            if (!owner->weakObject()) {
                EXPECT_EQ(owner->lockWeakObject(), nullptr);
                ++clearedFullObjects;
            }
        }
        EXPECT_GE(clearedFullObjects, 20 - conservativeSlack);
        heap.runListUpkeep(GCDOMHeap::ListUpkeep::All);
        EXPECT_LE(heap.weakMemberOwnerListSizeForTesting(), ownerListBase + 2 * conservativeSlack);
        collectAndSweep(vm);

        createUnpinnedWeakMemberOwnersPointingToLiveTarget(liveTarget.get(), 20);
        clobberStack();
        collectAndSweep(vm);
        EXPECT_LE(heap.weakMemberOwnerListSizeForTesting(), ownerListBase + 2 * conservativeSlack);
    }
}

static std::atomic<unsigned> s_optionBDestructorCount { 0 };
static std::atomic<unsigned> s_optionBDeathCallbackCount { 0 };
static std::atomic<unsigned> s_optionBDeferredWorkQueued { 0 };
static std::atomic<unsigned> s_optionBDeferredWorkRunCount { 0 };

static void optionBCountDestructor(GCTestObject&)
{
    ++s_optionBDestructorCount;
}

static void optionBCountDeathCallback()
{
    ++s_optionBDeathCallbackCount;
}

static void optionBTier2DestructorObserver(GCTestObject&)
{
    ++s_optionBDestructorCount;
    if (s_optionBDeferredWorkQueued.load() < 20) {
        ++s_optionBDeferredWorkQueued;
        deferUntilAfterSweep([] {
            ++s_optionBDeferredWorkRunCount;
        });
    }
}

NEVER_INLINE static void createOptionBDeadObjects(Vector<GCWeak<GCTestObject>>& weaks, Vector<TestPin<GCWeakMemberTestObject>>& weakMemberOwners, unsigned count, unsigned deathCallbackCount)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin object = GCTestObject::create(makeString("optb-dead"_s, i));
        weaks.append(object.get());
        if (i < weakMemberOwners.size())
            weakMemberOwners[i]->setWeakObject(object.ptr());
        if (i < deathCallbackCount)
            runAfterDeath(object.get(), optionBCountDeathCallback);
    }
}

NEVER_INLINE static void createOptionBLowerTierPreciseObjects(Vector<GCWeak<GCTestObject>>& weaks, Vector<uintptr_t>& maskedAddresses, uintptr_t addressMask, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        TestPin object = GCTestObject::create(makeString("optb-precise"_s, i));
        EXPECT_TRUE(JSC::PreciseAllocation::isPreciseAllocation(gcCell(object.get())));
        weaks.append(object.get());
        maskedAddresses.append(std::bit_cast<uintptr_t>(object.ptr()) ^ addressMask);
    }
}

NEVER_INLINE static void createOptionBTier2Batch(unsigned objectCount, unsigned deathCallbackCount)
{
    for (unsigned i = 0; i < objectCount; ++i) {
        TestPin object = GCTestObject::create();
        if (i < deathCallbackCount)
            runAfterDeath(object.get(), optionBCountDeathCallback);
    }
}

TEST(GCDOM, OptionBDefersDestructorsDuringMutatorAllocationUntilQuiescentRunLoop)
{
    auto& vm = mainThreadVM();
    if (JSC::Options::sweepSynchronously() || JSC::VM::isInMiniMode())
        return;

    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    Util::spinRunLoop(2);

    s_optionBDestructorCount = 0;
    s_optionBDeathCallbackCount = 0;
    GCTestObject::setDestructorObserverForTesting(optionBCountDestructor);
    auto restoreObserver = WTF::makeScopeExit([] {
        GCTestObject::setDestructorObserverForTesting(nullptr);
    });

    constexpr unsigned deadCount = 250;
    constexpr unsigned weakMemberCount = 20;
    constexpr unsigned deathCallbackCount = 20;

    Vector<TestPin<GCWeakMemberTestObject>> weakMemberOwners;
    for (unsigned i = 0; i < weakMemberCount; ++i)
        weakMemberOwners.append(GCWeakMemberTestObject::create());

    Vector<GCWeak<GCTestObject>> weaks;
    createOptionBDeadObjects(weaks, weakMemberOwners, deadCount, deathCallbackCount);
    clobberStack();

    vm.heap.collectSync(JSC::CollectionScope::Full);

    EXPECT_EQ(s_optionBDestructorCount.load(), 0u);
    EXPECT_EQ(s_optionBDeathCallbackCount.load(), 0u);
    EXPECT_GT(heap.deferredSweepBlockBytesForTesting(), 0u);

    unsigned clearedWeaks = 0;
    for (auto& weak : weaks)
        clearedWeaks += weak.isNull();
    EXPECT_GE(clearedWeaks, deadCount - conservativeSlack);

    unsigned clearedWeakMembers = 0;
    for (auto& owner : weakMemberOwners)
        clearedWeakMembers += !owner->weakObject();
    EXPECT_GE(clearedWeakMembers, weakMemberCount - conservativeSlack);

    Vector<TestPin<GCTestObject>> freshObjects;
    createPinnedObjects(freshObjects, 250);
    EXPECT_EQ(s_optionBDestructorCount.load(), 0u);
    EXPECT_EQ(s_optionBDeathCallbackCount.load(), 0u);

    EXPECT_EQ(vm.entryScope, nullptr);
    EXPECT_TRUE(Util::waitFor([&] {
        return s_optionBDestructorCount.load() >= deadCount - conservativeSlack
            && s_optionBDeathCallbackCount.load() >= deathCallbackCount - conservativeSlack;
    }));
    if (!JSC::Options::collectContinuously()) {
        EXPECT_TRUE(Util::waitFor([&] {
            return !heap.deferredSweepBlockBytesForTesting() && !heap.deferredSweepPreciseAllocationCountForTesting();
        }));
    }

    freshObjects.clear();
    weakMemberOwners.clear();
    clobberStack();
    collectAndSweep(vm);
}

TEST(GCDOM, OptionBDefersLowerTierPreciseAllocationsWithoutResurrection)
{
    auto& mainVM = mainThreadVM();
    if (JSC::Options::sweepSynchronously() || JSC::VM::isInMiniMode())
        return;

    {
        JSC::JSLockHolder mainLock(mainVM);
        collectAndSweep(mainVM);
        Util::spinRunLoop(2);
    }

    s_optionBDestructorCount = 0;
    GCTestObject::setDestructorObserverForTesting(optionBCountDestructor);
    auto restoreObserver = WTF::makeScopeExit([] {
        GCTestObject::setDestructorObserverForTesting(nullptr);
    });

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        auto& otherHeap = gcDOMHeap(*otherVM);

        constexpr unsigned count = JSC::JSCell::numberOfLowerTierPreciseCells;
        constexpr uintptr_t addressMask = 0x5a5a5a5a5a5a5a5aULL;
        Vector<GCWeak<GCTestObject>> weaks;
        Vector<uintptr_t> maskedAddresses;
        {
            GCDOMVMScope scope(*otherVM);
            createOptionBLowerTierPreciseObjects(weaks, maskedAddresses, addressMask, count);
        }
        clobberStack();

        otherVM->heap.collectSync(JSC::CollectionScope::Full);
        size_t deferredAfterFirstGC = otherHeap.deferredSweepPreciseAllocationCountForTesting();
        EXPECT_GT(deferredAfterFirstGC, 0u);
        EXPECT_GE(deferredAfterFirstGC, count - conservativeSlack);
        EXPECT_EQ(s_optionBDestructorCount.load(), 0u);

        std::array<bool, count> deadAfterFirstGC { };
        GCTestObject* deadRawPointer = nullptr;
        for (unsigned i = 0; i < count; ++i) {
            if (weaks[i].isNull()) {
                deadAfterFirstGC[i] = true;
                if (!deadRawPointer)
                    deadRawPointer = std::bit_cast<GCTestObject*>(maskedAddresses[i] ^ addressMask);
            }
        }
        ASSERT_NE(deadRawPointer, nullptr);

        otherVM->heap.collectSync(JSC::CollectionScope::Full);
        gcKeepAliveHere(deadRawPointer);

        size_t deferredAfterSecondGC = otherHeap.deferredSweepPreciseAllocationCountForTesting();
        EXPECT_GE(deferredAfterSecondGC, deferredAfterFirstGC);
        EXPECT_LE(deferredAfterSecondGC, static_cast<size_t>(count));
        EXPECT_EQ(s_optionBDestructorCount.load(), 0u);
        for (unsigned i = 0; i < count; ++i) {
            if (deadAfterFirstGC[i])
                EXPECT_TRUE(weaks[i].isNull());
        }

        EXPECT_EQ(otherVM->entryScope, nullptr);
        EXPECT_TRUE(Util::waitFor([&] {
            return !otherHeap.deferredSweepPreciseAllocationCountForTesting()
                && s_optionBDestructorCount.load() >= deferredAfterSecondGC;
        }));
        EXPECT_EQ(otherHeap.deferredSweepPreciseAllocationCountForTesting(), 0u);
        EXPECT_GE(s_optionBDestructorCount.load(), deferredAfterSecondGC);

        clobberStack();
        collectAndSweep(*otherVM);
        otherVM = nullptr;
    }
}

TEST(GCDOM, OptionBTier2BudgetFallbackSweepsPureDestructorsWithoutDrainingDeferredWork)
{
    auto& vm = mainThreadVM();
    if (JSC::Options::sweepSynchronously() || JSC::VM::isInMiniMode())
        return;

    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    Util::spinRunLoop(2);

    s_optionBDestructorCount = 0;
    s_optionBDeathCallbackCount = 0;
    s_optionBDeferredWorkQueued = 0;
    s_optionBDeferredWorkRunCount = 0;

    GCTestObject::setDestructorObserverForTesting(optionBTier2DestructorObserver);
    auto restoreObserver = WTF::makeScopeExit([] {
        GCTestObject::setDestructorObserverForTesting(nullptr);
    });

    constexpr size_t smallBudget = 2 * JSC::MarkedBlock::blockSize;
    heap.setDeferredSweepBudgetForTesting(smallBudget);
    auto restoreBudget = WTF::makeScopeExit([&] {
        heap.setDeferredSweepBudgetForTesting(std::nullopt);
    });

    constexpr unsigned rounds = 10;
    constexpr unsigned objectsPerRound = 350;
    constexpr unsigned deathCallbacksPerRound = 5;
    constexpr unsigned totalDeathCallbacks = rounds * deathCallbacksPerRound;
    size_t maxDeferredBytes = 0;

    for (unsigned round = 0; round < rounds; ++round) {
        createOptionBTier2Batch(objectsPerRound, deathCallbacksPerRound);
        clobberStack();
        vm.heap.collectSync(JSC::CollectionScope::Full);
        maxDeferredBytes = std::max(maxDeferredBytes, heap.deferredSweepBlockBytesForTesting());
        EXPECT_EQ(s_optionBDeathCallbackCount.load(), 0u);
        EXPECT_EQ(s_optionBDeferredWorkRunCount.load(), 0u);
    }

    size_t totalAllocatedBytes = static_cast<size_t>(rounds) * objectsPerRound * GCTestObject::s_gcTypeInfo.cellSize;
    EXPECT_GE(s_optionBDestructorCount.load(), objectsPerRound);
    EXPECT_LT(maxDeferredBytes, totalAllocatedBytes / 2);
    EXPECT_GT(s_optionBDeferredWorkQueued.load(), 0u);
    EXPECT_EQ(s_optionBDeathCallbackCount.load(), 0u);
    EXPECT_EQ(s_optionBDeferredWorkRunCount.load(), 0u);

    EXPECT_EQ(vm.entryScope, nullptr);
    EXPECT_TRUE(Util::waitFor([&] {
        return s_optionBDeferredWorkRunCount.load() == s_optionBDeferredWorkQueued.load()
            && s_optionBDeathCallbackCount.load() >= totalDeathCallbacks - conservativeSlack;
    }));
    EXPECT_EQ(s_optionBDeferredWorkRunCount.load(), s_optionBDeferredWorkQueued.load());
    EXPECT_GE(s_optionBDeathCallbackCount.load(), totalDeathCallbacks - conservativeSlack);

    clobberStack();
    collectAndSweep(vm);
}

class RefCountedTestEventTarget final : public RefCounted<RefCountedTestEventTarget>, public ScriptWrappableEventTarget {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(RefCountedTestEventTarget);
public:
    static Ref<RefCountedTestEventTarget> create(ScriptExecutionContext& context, Function<void()>&& onDestroy = { })
    {
        return adoptRef(*new RefCountedTestEventTarget(context, WTF::move(onDestroy)));
    }

    ~RefCountedTestEventTarget() final
    {
        if (m_onDestroy)
            m_onDestroy();
    }

    using RefCounted::ref;
    using RefCounted::deref;

private:
    RefCountedTestEventTarget(ScriptExecutionContext& context, Function<void()>&& onDestroy)
        : m_context(&context)
        , m_onDestroy(WTF::move(onDestroy))
    {
    }

    EventTargetInterfaceType eventTargetInterface() const final { return EventTargetInterfaceType::Invalid; }
    ScriptExecutionContext* scriptExecutionContext() const final { return m_context; }
    void refEventTarget() final { ref(); }
    void derefEventTarget() final { deref(); }

    ScriptExecutionContext* m_context;
    Function<void()> m_onDestroy;
};

NEVER_INLINE static void allocateYoungPersistentNode(Document& document, GCPersistent<Node>& slot, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& node = HTMLDivElement::create(document);
    weak = node;
    slot = &node;
}

NEVER_INLINE static void allocateYoungPersistentEventTargetNode(Document& document, GCPersistent<EventTarget>& slot, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto& node = HTMLDivElement::create(document);
    weak = node;
    slot = &node;
}

NEVER_INLINE static void allocateYoungPersistentDocument(GCPersistent<ScriptExecutionContext>& slot, GCWeak<Node, WeakPtrImplWithEventTargetData>& weak)
{
    auto settings = Settings::create(nullptr);
    auto& document = Document::create(settings.get(), aboutBlankURL());
    weak = document;
    slot = &document;
}

NEVER_INLINE static void allocateYoungPersistentGCObjects(Document& document, Vector<GCPersistent<GCObject>>& slots, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weaks.append(node);
        slots.append(static_cast<GCObject*>(&node));
    }
}

NEVER_INLINE static void populatePersistentHashContainers(Document& document, HashSet<GCPersistent<Node>>& set, HashMap<GCPersistent<Node>, unsigned>& map, Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>>& weaks, unsigned count, unsigned startIndex)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weaks.append(node);
        set.add(&node);
        map.set(&node, startIndex + i + 1);
    }
}

TEST(GCDOM, GCPersistentSetSlabAllocationFreelistWatermarkAndSpareBlock)
{
    static_assert(sizeof(GCPersistent<Node>) == 2 * sizeof(void*));
    static_assert(GCPersistentBlock::blockSize == 16 * 1024);
    static_assert(GCPersistentBlock::capacity > 2000);
    static_assert(GCPersistentSet::s_reAdmissionWatermark == 64);

    mainThreadVM();
    RefPtr vm = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder lock(*vm);
        initializeWorkerDOMVMForTesting(*vm);
        GCDOMVMScope scope(*vm);
        auto& heap = gcDOMHeap(*vm);

        EXPECT_EQ(heap.livePersistentCount(), 0u);
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 0u);
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
        EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);
        EXPECT_FALSE(heap.hasSparePersistentBlockForTesting());

        constexpr unsigned capacity = GCPersistentBlock::capacity;
        constexpr unsigned watermark = GCPersistentSet::s_reAdmissionWatermark;
        constexpr unsigned extraInBlock2 = 50;
        constexpr unsigned initialTotal = 2 * capacity + extraInBlock2;
        static_assert(initialTotal > 2500);

        auto* target = &GCTestObject::create("slab-target"_s);
        Vector<GCPersistent<GCTestObject>> persistents;
        persistents.reserveInitialCapacity(initialTotal);
        for (unsigned i = 0; i < initialTotal; ++i)
            persistents.append(target);

        EXPECT_EQ(heap.livePersistentCount(), initialTotal);
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);
        EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);
        EXPECT_FALSE(heap.hasSparePersistentBlockForTesting());
        if (!JSC::Options::slowPathAllocsBetweenGCs())
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 3u);

        collectAndSweep(*vm);
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
        EXPECT_EQ(heap.livePersistentCount(), initialTotal);
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);

        for (unsigned i = 0; i < watermark - 1; ++i)
            persistents[i].clear();
        EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);
        EXPECT_EQ(heap.livePersistentCount(), initialTotal - (watermark - 1));

        persistents[watermark - 1].clear();
        EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 1u);
        EXPECT_EQ(heap.livePersistentCount(), initialTotal - watermark);

        Vector<GCPersistent<GCTestObject>> reusedPersistents;
        constexpr unsigned remainingInBlock2 = capacity - extraInBlock2;
        reusedPersistents.reserveInitialCapacity(remainingInBlock2 + watermark);
        for (unsigned i = 0; i < remainingInBlock2; ++i)
            reusedPersistents.append(target);
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);
        EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 1u);

        reusedPersistents.append(target);
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);
        EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);

        for (unsigned i = 1; i < watermark; ++i)
            reusedPersistents.append(target);
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);
        EXPECT_EQ(heap.livePersistentCount(), 3 * capacity);

        for (unsigned i = capacity; i < 2 * capacity; ++i)
            persistents[i].clear();
        EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);
        EXPECT_TRUE(heap.hasSparePersistentBlockForTesting());
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);
        EXPECT_EQ(heap.livePersistentCount(), 2 * capacity);

        GCPersistent<GCTestObject> block1Anchor { target };
        EXPECT_FALSE(heap.hasSparePersistentBlockForTesting());
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);
        EXPECT_EQ(heap.livePersistentCount(), 2 * capacity + 1);

        for (unsigned i = 2 * capacity; i < initialTotal; ++i)
            persistents[i].clear();
        for (unsigned i = 0; i < remainingInBlock2; ++i)
            reusedPersistents[i].clear();
        EXPECT_TRUE(heap.hasSparePersistentBlockForTesting());
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 3u);
        EXPECT_EQ(heap.livePersistentCount(), capacity + 1);

        for (unsigned i = watermark; i < capacity; ++i)
            persistents[i].clear();
        for (unsigned i = remainingInBlock2; i < reusedPersistents.size(); ++i)
            reusedPersistents[i].clear();
        EXPECT_TRUE(heap.hasSparePersistentBlockForTesting());
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 2u);
        EXPECT_EQ(heap.livePersistentCount(), 1u);

        block1Anchor.clear();
        EXPECT_FALSE(heap.hasSparePersistentBlockForTesting());
        EXPECT_EQ(heap.persistentBlockCountForTesting(), 1u);
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
        EXPECT_EQ(heap.livePersistentCount(), 0u);

        gcKeepAliveHere(target);
        target = nullptr;
        collectAndSweep(*vm);
        EXPECT_TRUE(heap.releasePersistentsBeforeVMDestruction());
        vm = nullptr;
    }
}

TEST(GCDOM, GCPersistentSetEdenDirtyBlocksAndFullGCVisiting)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    size_t persistentBase = heap.livePersistentCount();
    constexpr unsigned capacity = GCPersistentBlock::capacity;
    constexpr unsigned initialCount = capacity + 10;

    Vector<GCPersistent<Node>> persistents;
    Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> weaks;
    persistents.reserveInitialCapacity(initialCount);
    weaks.reserveInitialCapacity(initialCount);
    createPersistentNodes(document, persistents, weaks, initialCount);
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + initialCount);
    EXPECT_GE(heap.persistentBlockCountForTesting(), 2u);

    clobberStack();
    collectAndSweep(vm);
    EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
    for (unsigned i = 0; i < initialCount; ++i)
        EXPECT_EQ(weaks[i].get(), persistents[i].get());

    GCPersistent<Node> youngAllocated;
    GCWeak<Node, WeakPtrImplWithEventTargetData> youngAllocatedWeak;
    allocateYoungPersistentNode(document, youngAllocated, youngAllocatedWeak);
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + initialCount + 1);
    if (!JSC::Options::slowPathAllocsBetweenGCs())
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 1u);

    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
    EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
    EXPECT_EQ(youngAllocatedWeak.get(), youngAllocated.get());

    constexpr unsigned overwriteCount = 16;
    Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> overwrittenOldWeaks;
    Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> overwrittenYoungWeaks;
    overwrittenOldWeaks.reserveInitialCapacity(overwriteCount);
    overwrittenYoungWeaks.reserveInitialCapacity(overwriteCount);
    size_t countBeforeOverwrite = heap.livePersistentCount();
    for (unsigned i = 0; i < overwriteCount; ++i) {
        overwrittenOldWeaks.append(weaks[i]);
        GCWeak<Node, WeakPtrImplWithEventTargetData> newWeak;
        allocateYoungPersistentNode(document, persistents[i], newWeak);
        overwrittenYoungWeaks.append(newWeak);
        weaks[i] = newWeak;
    }
    EXPECT_EQ(heap.livePersistentCount(), countBeforeOverwrite);
    if (!JSC::Options::slowPathAllocsBetweenGCs())
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 1u);

    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
    EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
    for (unsigned i = 0; i < overwriteCount; ++i)
        EXPECT_EQ(overwrittenYoungWeaks[i].get(), persistents[i].get());

    EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
    for (unsigned i = 0; i < initialCount; ++i)
        EXPECT_EQ(weaks[i].get(), persistents[i].get());
    EXPECT_EQ(youngAllocatedWeak.get(), youngAllocated.get());

    unsigned collectedOld = 0;
    for (auto& weak : overwrittenOldWeaks)
        collectedOld += weak.isNull();
    EXPECT_GE(collectedOld, overwriteCount - conservativeSlack);

    GCPersistent<Node> duplicatePersistent { persistents[0] };
    EXPECT_EQ(heap.livePersistentCount(), countBeforeOverwrite + 1);
    unsigned cellPinCount = 0;
    for (auto& [cell, name, count] : heap.pinnedCellsForTesting()) {
        if (cell == gcCell(*persistents[0]))
            cellPinCount = count;
    }
    EXPECT_EQ(cellPinCount, 2u);

    duplicatePersistent.clear();
    youngAllocated.clear();
    persistents.clear();
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    clobberStack();
    collectAndSweep(vm);
}

TEST(GCDOM, GCPersistentDynamicEventTargetAndScriptExecutionContext)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    {
        size_t persistentBase = heap.livePersistentCount();

        Ref concreteRefCounted = EventTarget::create(document);
        EXPECT_FALSE(GCMemberTraits<EventTarget>::isGCObject(concreteRefCounted.get()));

        bool rc1Destroyed = false;
        EventTarget* observedInRC1Destroy = nullptr;
        size_t observedSlotsInRC1Destroy = 0;
        GCPersistent<EventTarget> target;

        Ref rc1 = RefCountedTestEventTarget::create(document, [&] {
            rc1Destroyed = true;
            observedInRC1Destroy = target.get();
            observedSlotsInRC1Destroy = heap.livePersistentCount();
        });
        EXPECT_FALSE(GCMemberTraits<EventTarget>::isGCObject(rc1.get()));
        EXPECT_EQ(rc1->refCount(), 1u);

        target = rc1.ptr();
        EXPECT_EQ(target.get(), rc1.ptr());
        EXPECT_EQ(rc1->refCount(), 2u);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        {
            GCPersistent<EventTarget> copy { target };
            EXPECT_EQ(rc1->refCount(), 3u);
            EXPECT_EQ(heap.livePersistentCount(), persistentBase);
            auto& selfRef = copy;
            copy = selfRef;
            EXPECT_EQ(rc1->refCount(), 3u);
        }
        EXPECT_EQ(rc1->refCount(), 2u);

        Ref rc2 = RefCountedTestEventTarget::create(document);
        target = rc1.ptr();
        EXPECT_EQ(rc1->refCount(), 2u);
        EventTarget* rc1Raw = rc1.ptr();
        {
            RefPtr dropRC1 = WTF::move(rc1);
            dropRC1 = nullptr;
        }
        EXPECT_FALSE(rc1Destroyed);
        target = rc2.ptr();
        EXPECT_TRUE(rc1Destroyed);
        EXPECT_EQ(observedInRC1Destroy, rc2.ptr());
        EXPECT_EQ(observedSlotsInRC1Destroy, persistentBase);
        EXPECT_EQ(rc2->refCount(), 2u);
        EXPECT_NE(target.get(), rc1Raw);

        bool rc3Destroyed = false;
        EventTarget* observedInRC3Destroy = nullptr;
        size_t observedSlotsInRC3Destroy = 0;
        {
            Ref rc3 = RefCountedTestEventTarget::create(document, [&] {
                rc3Destroyed = true;
                observedInRC3Destroy = target.get();
                observedSlotsInRC3Destroy = heap.livePersistentCount();
            });
            target = rc3.ptr();
            EXPECT_EQ(rc2->refCount(), 1u);
            EXPECT_EQ(rc3->refCount(), 2u);
        }
        EXPECT_FALSE(rc3Destroyed);
        auto& div1 = HTMLDivElement::create(document);
        EXPECT_TRUE(GCMemberTraits<EventTarget>::isGCObject(div1));
        target = &div1;
        EXPECT_TRUE(rc3Destroyed);
        EXPECT_EQ(observedInRC3Destroy, &div1);
        EXPECT_EQ(observedSlotsInRC3Destroy, persistentBase + 1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        auto& gcEventTarget = GCTestEventTarget::create("dynamic-et"_s);
        EXPECT_TRUE(GCMemberTraits<EventTarget>::isGCObject(gcEventTarget));
        target = &gcEventTarget;
        EXPECT_EQ(target.get(), &gcEventTarget);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        {
            GCPersistent<EventTarget> copyGC { target };
            EXPECT_EQ(copyGC.get(), &gcEventTarget);
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

            GCPersistent<HTMLDivElement> divPersistent { &div1 };
            GCPersistent<EventTarget> converted { divPersistent };
            EXPECT_EQ(converted.get(), &div1);
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 4);
        }
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        collectAndSweep(vm);
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
        GCWeak<Node, WeakPtrImplWithEventTargetData> youngETWeak;
        allocateYoungPersistentEventTargetNode(document, target, youngETWeak);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        EXPECT_EQ(youngETWeak.get(), target.get());

        target = concreteRefCounted.ptr();
        EXPECT_EQ(target.get(), concreteRefCounted.ptr());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        target = nullptr;
        EXPECT_EQ(target.get(), nullptr);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        bool deferredDestroyed = false;
        GCPersistent<EventTarget> deferredTarget;
        {
            Ref rcDeferred = RefCountedTestEventTarget::create(document, [&] {
                deferredDestroyed = true;
            });
            deferredTarget = rcDeferred.ptr();
        }
        EXPECT_FALSE(deferredDestroyed);
        {
            auto& sentinel = GCTestObject::create();
            GCSweepScope sweepScope(gcCell(sentinel));
            EXPECT_TRUE(isInGCDestructor());
            deferredTarget.clear();
            EXPECT_EQ(deferredTarget.get(), nullptr);
            EXPECT_FALSE(deferredDestroyed);
            gcKeepAliveHere(&sentinel);
        }
        EXPECT_FALSE(deferredDestroyed);
        drainDeferredGCWork(vm);
        EXPECT_TRUE(deferredDestroyed);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    }

    {
        size_t persistentBase = heap.livePersistentCount();
        EXPECT_TRUE(GCMemberTraits<ScriptExecutionContext>::isGCObject(document.get()));

        GCPersistent<ScriptExecutionContext> ctxPersistent;
        GCWeak<Node, WeakPtrImplWithEventTargetData> doc1Weak;
        allocateYoungPersistentDocument(ctxPersistent, doc1Weak);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
        ASSERT_TRUE(ctxPersistent);

        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        EXPECT_EQ(doc1Weak.get(), downcast<Document>(ctxPersistent.get()));
        clobberStack();
        collectAndSweep(vm);
        EXPECT_EQ(doc1Weak.get(), downcast<Document>(ctxPersistent.get()));

        {
            GCPersistent<ScriptExecutionContext> copy { ctxPersistent };
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);
            GCPersistent<ScriptExecutionContext> moved { WTF::move(copy) };
            EXPECT_EQ(copy.get(), nullptr);
            EXPECT_EQ(moved.get(), ctxPersistent.get());
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);
            auto& selfRef = moved;
            moved = selfRef;
            EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);
        }
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        collectAndSweep(vm);
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
        GCWeak<Node, WeakPtrImplWithEventTargetData> doc2Weak;
        allocateYoungPersistentDocument(ctxPersistent, doc2Weak);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
        if (!JSC::Options::slowPathAllocsBetweenGCs())
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 1u);
        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
        EXPECT_EQ(doc2Weak.get(), downcast<Document>(ctxPersistent.get()));

        ctxPersistent.clear();
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    }

    bool ranEmptyContextChecks = false;
    callOnIDBSerializationThreadAndWait([&](JSC::JSGlobalObject& globalObject) {
        auto& idbVM = globalObject.vm();
        JSC::JSLockHolder idbLock(idbVM);
        auto* domGlobal = static_cast<JSDOMGlobalObject*>(&globalObject);
        auto* emptyContext = domGlobal->scriptExecutionContext();
        ASSERT_NE(emptyContext, nullptr);
        EXPECT_TRUE(emptyContext->isEmptyScriptExecutionContext());
        EXPECT_FALSE(GCMemberTraits<ScriptExecutionContext>::isGCObject(*emptyContext));

        auto& idbHeap = gcDOMHeap(idbVM);
        size_t idbPersistentBase = idbHeap.livePersistentCount();

        {
            GCPersistent<ScriptExecutionContext> p1 { emptyContext };
            EXPECT_EQ(p1.get(), emptyContext);
            EXPECT_EQ(idbHeap.livePersistentCount(), idbPersistentBase);

            GCPersistent<ScriptExecutionContext> p2 { p1 };
            EXPECT_EQ(p2.get(), emptyContext);
            EXPECT_EQ(idbHeap.livePersistentCount(), idbPersistentBase);

            GCPersistent<ScriptExecutionContext> p3 { WTF::move(p2) };
            EXPECT_EQ(p2.get(), nullptr);
            EXPECT_EQ(p3.get(), emptyContext);
            EXPECT_EQ(idbHeap.livePersistentCount(), idbPersistentBase);

            auto& selfRef = p3;
            p3 = selfRef;
            EXPECT_EQ(p3.get(), emptyContext);

            {
                GCDOMVMScope scope(idbVM);
                auto& sentinel = GCTestObject::create();
                GCSweepScope sweepScope(gcCell(sentinel));
                EXPECT_TRUE(isInGCDestructor());
                p3.clear();
                EXPECT_EQ(p3.get(), nullptr);
                gcKeepAliveHere(&sentinel);
            }
            drainDeferredGCWork(idbVM);
            p1.clear();
        }
        EXPECT_EQ(idbHeap.livePersistentCount(), idbPersistentBase);
        ranEmptyContextChecks = true;
    });
    EXPECT_TRUE(ranEmptyContextChecks);
}

TEST(GCDOM, GCPersistentGCObjectBaseAndTraits)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    size_t persistentBase = heap.livePersistentCount();

    constexpr unsigned count = 20;
    Vector<GCPersistent<GCObject>> basePersistents;
    Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> nodeWeaks;
    allocateYoungPersistentGCObjects(document, basePersistents, nodeWeaks, count);
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + count);

    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
    for (unsigned i = 0; i < count; ++i)
        EXPECT_EQ(nodeWeaks[i].get(), static_cast<Node*>(basePersistents[i].get()));

    clobberStack();
    collectAndSweep(vm);
    for (unsigned i = 0; i < count; ++i)
        EXPECT_EQ(nodeWeaks[i].get(), static_cast<Node*>(basePersistents[i].get()));

    GCPersistent<GCObject>& basePersistent = basePersistents[0];
    auto& testObject = GCTestObject::create("gcobject-base"_s);
    auto& testEventTarget = GCTestEventTarget::create("gcobject-et"_s);
    basePersistent = static_cast<GCObject*>(&testObject);
    EXPECT_EQ(basePersistent.get(), static_cast<GCObject*>(&testObject));
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + count);

    basePersistent = static_cast<GCObject*>(&testEventTarget);
    EXPECT_EQ(basePersistent.get(), static_cast<GCObject*>(&testEventTarget));
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + count);
    gcKeepAliveHere(&testObject);
    gcKeepAliveHere(&testEventTarget);

    basePersistent = static_cast<GCObject*>(document.ptr());
    EXPECT_EQ(basePersistent.get(), static_cast<GCObject*>(document.ptr()));
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + count);

    {
        GCPersistent<TreeScope> treeScopePersistent { &static_cast<TreeScope&>(document.get()) };
        EXPECT_EQ(treeScopePersistent.get(), &static_cast<TreeScope&>(document.get()));
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + count + 1);

        GCPersistent<const Node> constNodePersistent { document.ptr() };
        EXPECT_EQ(constNodePersistent.get(), document.ptr());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + count + 2);
    }
    EXPECT_EQ(heap.livePersistentCount(), persistentBase + count);

    basePersistents.clear();
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);

    clobberStack();
    collectAndSweep(vm);
    unsigned collected = 0;
    for (auto& weak : nodeWeaks)
        collected += weak.isNull();
    EXPECT_GE(collected, count - conservativeSlack);
}

TEST(GCDOM, GCPersistentMoveCopySelfAssignAndHashTable)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    size_t persistentBase = heap.livePersistentCount();

    {
        auto& div1 = HTMLDivElement::create(document);
        auto& div2 = HTMLDivElement::create(document);

        GCPersistent<HTMLDivElement> p1 { &div1 };
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        GCPersistent<HTMLDivElement> p2 { p1 };
        EXPECT_EQ(p2.get(), &div1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        GCPersistent<HTMLDivElement> p3 { WTF::move(p2) };
        EXPECT_EQ(p2.get(), nullptr);
        EXPECT_EQ(p3.get(), &div1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        GCPersistent<Node> pBase { WTF::move(p3) };
        EXPECT_EQ(p3.get(), nullptr);
        EXPECT_EQ(pBase.get(), &div1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        auto& pBaseSelf = pBase;
        pBase = pBaseSelf;
        EXPECT_EQ(pBase.get(), &div1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        pBase = WTF::move(pBaseSelf);
        EXPECT_EQ(pBase.get(), &div1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        GCPersistent<Node> pOther { &div2 };
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 3);
        pBase = WTF::move(pOther);
        EXPECT_EQ(pOther.get(), nullptr);
        EXPECT_EQ(pBase.get(), &div2);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        pBase = p1;
        EXPECT_EQ(pBase.get(), &div1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        GCPersistent<Node> pSwap { &div2 };
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 3);
        pBase.swap(pSwap);
        EXPECT_EQ(pBase.get(), &div2);
        EXPECT_EQ(pSwap.get(), &div1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 3);
    }
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);

    {
        GCPersistent<Node> emptyNode(WTF::HashTableEmptyValue);
        GCPersistent<Node> deletedNode(WTF::HashTableDeletedValue);
        GCPersistent<Node> deletedNodeCopy(deletedNode);
        EXPECT_TRUE(emptyNode.isHashTableEmptyValue());
        EXPECT_FALSE(emptyNode.isHashTableDeletedValue());
        EXPECT_TRUE(deletedNode.isHashTableDeletedValue());
        EXPECT_TRUE(deletedNodeCopy.isHashTableDeletedValue());

        GCPersistent<EventTarget> emptyET(WTF::HashTableEmptyValue);
        GCPersistent<EventTarget> deletedET(WTF::HashTableDeletedValue);
        GCPersistent<EventTarget> deletedETCopy(deletedET);
        EXPECT_TRUE(emptyET.isHashTableEmptyValue());
        EXPECT_TRUE(deletedET.isHashTableDeletedValue());
        EXPECT_TRUE(deletedETCopy.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    }
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);

    {
        HashSet<GCPersistent<Node>> set;
        HashMap<GCPersistent<Node>, unsigned> map;
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> weaks;
        populatePersistentHashContainers(document, set, map, weaks, 50, 0);
        EXPECT_EQ(set.size(), 50u);
        EXPECT_EQ(map.size(), 50u);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 100);

        for (unsigned i = 0; i < 25; ++i) {
            Node* node = weaks[i].get();
            ASSERT_NE(node, nullptr);
            EXPECT_TRUE(set.contains(node));
            EXPECT_EQ(map.get(node), i + 1);
            EXPECT_TRUE(set.remove(node));
            EXPECT_TRUE(map.remove(node));
        }
        EXPECT_EQ(set.size(), 25u);
        EXPECT_EQ(map.size(), 25u);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 50);

        clobberStack();
        collectAndSweep(vm);

        unsigned collectedRemoved = 0;
        for (unsigned i = 0; i < 25; ++i)
            collectedRemoved += weaks[i].isNull();
        EXPECT_GE(collectedRemoved, 25 - conservativeSlack);

        for (unsigned i = 25; i < 50; ++i) {
            Node* node = weaks[i].get();
            ASSERT_NE(node, nullptr);
            EXPECT_TRUE(set.contains(node));
            EXPECT_EQ(map.get(node), i + 1);
        }

        populatePersistentHashContainers(document, set, map, weaks, 100, 50);
        EXPECT_EQ(set.size(), 125u);
        EXPECT_EQ(map.size(), 125u);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 250);

        clobberStack();
        collectAndSweep(vm);
        for (unsigned i = 25; i < 150; ++i) {
            Node* node = weaks[i].get();
            ASSERT_NE(node, nullptr);
            EXPECT_TRUE(set.contains(node));
            EXPECT_EQ(map.get(node), i + 1);
        }

        set.clear();
        map.clear();
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        clobberStack();
        collectAndSweep(vm);
        unsigned collectedAll = 0;
        for (unsigned i = 25; i < 150; ++i)
            collectedAll += weaks[i].isNull();
        EXPECT_GE(collectedAll, 125 - conservativeSlack);
    }
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);
}

NEVER_INLINE static void registerDeathCallbackOwningPersistent()
{
    auto& owner = GCTestObject::create("worker-callback-owner"_s);
    auto& held = GCTestObject::create("worker-callback-held"_s);
    runAfterDeath(owner, [heldPersistent = GCPersistent<GCTestObject>(&held)] mutable {
        heldPersistent.clear();
    });
}

TEST(GCDOM, GCPersistentMultiVMIsolationAndTeardown)
{
    auto& mainVM = mainThreadVM();
    auto& mainHeap = gcDOMHeap(mainVM);
    {
        JSC::JSLockHolder mainLock(mainVM);
        collectAndSweep(mainVM);
    }
    size_t mainBase = mainHeap.livePersistentCount();

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder mainLock(mainVM);
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        auto& otherHeap = gcDOMHeap(*otherVM);

        auto* mainObj = &GCTestObject::create("main-vm"_s);
        GCTestObject* otherObj = nullptr;
        {
            GCDOMVMScope scope(*otherVM);
            otherObj = &GCTestObject::create("other-vm"_s);
        }
        EXPECT_EQ(&currentThreadDOMVM(), &mainVM);

        {
            GCPersistent<GCTestObject> p { otherObj };
            EXPECT_EQ(mainHeap.livePersistentCount(), mainBase);
            EXPECT_EQ(otherHeap.livePersistentCount(), 1u);

            p = mainObj;
            EXPECT_EQ(mainHeap.livePersistentCount(), mainBase + 1);
            EXPECT_EQ(otherHeap.livePersistentCount(), 0u);

            p = otherObj;
            EXPECT_EQ(mainHeap.livePersistentCount(), mainBase);
            EXPECT_EQ(otherHeap.livePersistentCount(), 1u);
        }
        EXPECT_EQ(mainHeap.livePersistentCount(), mainBase);
        EXPECT_EQ(otherHeap.livePersistentCount(), 0u);

        gcKeepAliveHere(mainObj);
        gcKeepAliveHere(otherObj);
        otherObj = nullptr;
        EXPECT_TRUE(otherHeap.releasePersistentsBeforeVMDestruction());
        otherVM = nullptr;
    }

    unsigned liveAfterWorkerTeardown = 0;
    unsigned baseObjects = GCTestObject::liveCount();
    Thread::create("GCDOM persistent worker"_s, [&] {
        RefPtr workerVM = JSC::VM::create(JSC::HeapType::Small);
        {
            JSC::JSLockHolder lock(*workerVM);
            initializeWorkerDOMVMForTesting(*workerVM);
            setThreadDefaultDOMVM(workerVM.get());
            auto& workerHeap = gcDOMHeap(*workerVM);

            {
                Vector<GCPersistent<GCTestObject>> persistents;
                for (unsigned i = 0; i < 40; ++i)
                    persistents.append(&GCTestObject::create(makeString("worker-p"_s, i)));
                EXPECT_EQ(workerHeap.livePersistentCount(), 40u);
                EXPECT_EQ(mainHeap.livePersistentCount(), mainBase);

                collectAndSweep(*workerVM);
                for (unsigned i = 0; i < 40; ++i)
                    EXPECT_EQ(persistents[i]->name(), makeString("worker-p"_s, i));
            }
            EXPECT_EQ(workerHeap.livePersistentCount(), 0u);

            registerDeathCallbackOwningPersistent();
            clobberStack();
            EXPECT_EQ(workerHeap.livePersistentCount(), 1u);
            EXPECT_TRUE(workerHeap.releasePersistentsBeforeVMDestruction());
            EXPECT_EQ(workerHeap.livePersistentCount(), 0u);
            workerVM = nullptr;
        }
        setThreadDefaultDOMVM(nullptr);
        liveAfterWorkerTeardown = GCTestObject::liveCount();
    })->waitForCompletion();

    EXPECT_LE(liveAfterWorkerTeardown, baseObjects + conservativeSlack);
    EXPECT_EQ(mainHeap.livePersistentCount(), mainBase);
}

TEST(GCDOMDeathTest, ReleasePersistentsBeforeVMDestructionDetectsLeakedGCPersistent)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    ASSERT_DEATH_IF_SUPPORTED({
        mainThreadVM();
        RefPtr workerVM = JSC::VM::create(JSC::HeapType::Small);
        JSC::JSLockHolder lock(*workerVM);
        initializeWorkerDOMVMForTesting(*workerVM);
        auto& workerHeap = gcDOMHeap(*workerVM);

        auto* leakedPersistent = new GCPersistent<GCTestObject>();
        {
            GCDOMVMScope scope(*workerVM);
            *leakedPersistent = &GCTestObject::create("leaked-persistent"_s);
        }
        clobberStack();
        UNUSED_VARIABLE(workerHeap.releasePersistentsBeforeVMDestruction());
    }, "is still pinned");
}

class RefCountedTestActiveDOMObject final : public RefCounted<RefCountedTestActiveDOMObject>, public ActiveDOMObject {
    WTF_MAKE_TZONE_ALLOCATED_INLINE(RefCountedTestActiveDOMObject);
public:
    static Ref<RefCountedTestActiveDOMObject> create(Document& document, Function<void()>&& onDestroy = { })
    {
        Ref object = adoptRef(*new RefCountedTestActiveDOMObject(document, WTF::move(onDestroy)));
        object->suspendIfNeeded();
        return object;
    }

    ~RefCountedTestActiveDOMObject() final
    {
        if (m_onDestroy)
            m_onDestroy();
    }

    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    RefCountedTestActiveDOMObject(Document& document, Function<void()>&& onDestroy)
        : ActiveDOMObject(document)
        , m_onDestroy(WTF::move(onDestroy))
    {
    }

    Function<void()> m_onDestroy;
};

NEVER_INLINE static void detachCanvasAndAcquireContextPersistentSlot(
    Document& document,
    const String& elementId,
    GCWeak<Node, WeakPtrImplWithEventTargetData>& canvasWeak,
    CanvasRenderingContext*& outContext,
    JSC::JSCell**& outPersistentSlot)
{
    auto* element = document.getElementById(elementId);
    ASSERT_NE(element, nullptr);
    auto& canvas = downcast<HTMLCanvasElement>(*element);
    auto* context = canvas.renderingContext();
    ASSERT_NE(context, nullptr);
    EXPECT_TRUE(GCMemberTraits<CanvasRenderingContext>::isGCObject(*context));
    EXPECT_EQ(GCMemberTraits<CanvasRenderingContext>::gcCellForGCObject(*context), gcCell(canvas));

    canvasWeak = canvas;
    outContext = context;
    outPersistentSlot = gcPersistentAllocate(GCMemberTraits<CanvasRenderingContext>::gcCellForGCObject(*context));
    canvas.remove();
}

NEVER_INLINE static void detachCanvasAndRootViaActiveDOMObject(
    Document& document,
    const String& elementId,
    GCWeak<Node, WeakPtrImplWithEventTargetData>& canvasWeak,
    GCPersistent<ActiveDOMObject>& outActivePersistent)
{
    auto* element = document.getElementById(elementId);
    ASSERT_NE(element, nullptr);
    auto& canvas = downcast<HTMLCanvasElement>(*element);
    ASSERT_NE(canvas.renderingContext(), nullptr);
    EXPECT_TRUE(GCMemberTraits<ActiveDOMObject>::isGCObject(static_cast<const ActiveDOMObject&>(canvas)));
    EXPECT_EQ(GCMemberTraits<ActiveDOMObject>::gcCellForGCObject(static_cast<const ActiveDOMObject&>(canvas)), gcCell(canvas));

    canvasWeak = canvas;
    outActivePersistent = static_cast<ActiveDOMObject*>(&canvas);
    canvas.remove();
}

NEVER_INLINE static void detachCanvasAndCreatePendingActivity(
    Document& document,
    const String& elementId,
    GCWeak<Node, WeakPtrImplWithEventTargetData>& canvasWeak,
    RefPtr<ActiveDOMObject::PendingActivity<HTMLCanvasElement>>& outActivity)
{
    auto* element = document.getElementById(elementId);
    ASSERT_NE(element, nullptr);
    auto& canvas = downcast<HTMLCanvasElement>(*element);
    ASSERT_NE(canvas.renderingContext(), nullptr);
    canvasWeak = canvas;
    outActivity = canvas.makePendingActivity(canvas);
    canvas.remove();
}

static Ref<Page> createScriptableTestPage()
{
    JSC::initialize();
    WTF::initializeMainThread();
    ensureTestPlatformStrategiesInstalled();
    ProcessWarming::prewarmGlobally();

    auto configuration = pageConfigurationWithEmptyClients(std::nullopt, PAL::SessionID::defaultSessionID());
    std::get<PageConfiguration::LocalMainFrameCreationParameters>(configuration.mainFrameCreationParameters).effectiveSandboxFlags = { };
    Ref page = Page::create(WTF::move(configuration));
    page->settings().setScriptEnabled(true);
    page->settings().setAcceleratedCompositingEnabled(false);
    RefPtr frame = page->localMainFrame();
    RELEASE_ASSERT(frame);
    frame->setView(LocalFrameView::create(*frame, IntSize { 800, 600 }));
    frame->init();
    return page;
}

TEST(GCDOM, CanvasRenderingContextAndActiveDOMObjectPersistentRooting)
{
    static_assert(GCMemberTraits<CanvasRenderingContext>::kind == GCMemberKind::Dynamic);
    static_assert(GCMemberTraits<GPUBasedCanvasRenderingContext>::kind == GCMemberKind::Dynamic);
    static_assert(GCMemberTraits<ActiveDOMObject>::kind == GCMemberKind::Dynamic);

    Ref page = createScriptableTestPage();
    RefPtr frame = page->localMainFrame();
    ASSERT_NE(frame.get(), nullptr);
    loadHTMLIntoTestPage(*frame, "<canvas id='c2d' width='32' height='32'></canvas><canvas id='cactive' width='32' height='32'></canvas><canvas id='cpending' width='32' height='32'></canvas>"_s);
    auto* document = page->localTopDocument();
    ASSERT_NE(document, nullptr);

    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);

    frame->script().executeScriptInWorldIgnoringException(
        mainThreadNormalWorldSingleton(),
        "(() => {"
        "  const c1 = document.getElementById('c2d').getContext('2d'); c1.fillRect(0, 0, 8, 8);"
        "  const c2 = document.getElementById('cactive').getContext('2d'); c2.fillRect(0, 0, 8, 8);"
        "  const c3 = document.getElementById('cpending').getContext('2d'); c3.fillRect(0, 0, 8, 8);"
        "})()"_s,
        JSC::SourceTaintedOrigin::Untainted);

    collectAndSweep(vm);
    size_t persistentBase = heap.livePersistentCount();

    {
        GCWeak<Node, WeakPtrImplWithEventTargetData> canvasWeak;
        CanvasRenderingContext* context = nullptr;
        JSC::JSCell** persistentSlot = nullptr;
        detachCanvasAndAcquireContextPersistentSlot(*document, "c2d"_s, canvasWeak, context, persistentSlot);
        ASSERT_NE(persistentSlot, nullptr);
        ASSERT_NE(context, nullptr);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        ASSERT_FALSE(canvasWeak.isNull());
        EXPECT_EQ(downcast<HTMLCanvasElement>(canvasWeak.get())->renderingContext(), context);

        clobberStack();
        collectAndSweep(vm);
        ASSERT_FALSE(canvasWeak.isNull());
        EXPECT_EQ(downcast<HTMLCanvasElement>(canvasWeak.get())->renderingContext(), context);
        EXPECT_TRUE(GCMemberTraits<CanvasRenderingContext>::isGCObject(*context));

        gcPersistentDeallocate(persistentSlot);
        persistentSlot = nullptr;
        context = nullptr;
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        clobberStack();
        collectAndSweep(vm);
        clobberStack();
        collectAndSweep(vm);
        EXPECT_TRUE(canvasWeak.isNull());
    }

    {
        GCWeak<Node, WeakPtrImplWithEventTargetData> activeCanvasWeak;
        GCPersistent<ActiveDOMObject> activePersistent;
        detachCanvasAndRootViaActiveDOMObject(*document, "cactive"_s, activeCanvasWeak, activePersistent);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        ASSERT_FALSE(activeCanvasWeak.isNull());
        EXPECT_NE(downcast<HTMLCanvasElement>(activeCanvasWeak.get())->renderingContext(), nullptr);

        clobberStack();
        collectAndSweep(vm);
        ASSERT_FALSE(activeCanvasWeak.isNull());
        EXPECT_NE(downcast<HTMLCanvasElement>(activeCanvasWeak.get())->renderingContext(), nullptr);

        bool rcDestroyed = false;
        {
            Ref rcActive = RefCountedTestActiveDOMObject::create(*document, [&] {
                rcDestroyed = true;
            });
            EXPECT_FALSE(GCMemberTraits<ActiveDOMObject>::isGCObject(rcActive.get()));
            activePersistent = rcActive.ptr();
            EXPECT_EQ(rcActive->refCount(), 2u);
            EXPECT_EQ(heap.livePersistentCount(), persistentBase);
        }
        EXPECT_FALSE(rcDestroyed);

        clobberStack();
        collectAndSweep(vm);
        clobberStack();
        collectAndSweep(vm);
        EXPECT_TRUE(activeCanvasWeak.isNull());

        activePersistent.clear();
        EXPECT_TRUE(rcDestroyed);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    }

    {
        GCWeak<Node, WeakPtrImplWithEventTargetData> pendingCanvasWeak;
        RefPtr<ActiveDOMObject::PendingActivity<HTMLCanvasElement>> activity;
        detachCanvasAndCreatePendingActivity(*document, "cpending"_s, pendingCanvasWeak, activity);
        ASSERT_NE(activity.get(), nullptr);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        clobberStack();
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
        ASSERT_FALSE(pendingCanvasWeak.isNull());

        clobberStack();
        collectAndSweep(vm);
        ASSERT_FALSE(pendingCanvasWeak.isNull());

        activity = nullptr;
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        clobberStack();
        collectAndSweep(vm);
        clobberStack();
        collectAndSweep(vm);
        EXPECT_TRUE(pendingCanvasWeak.isNull());
    }

    {
        JSC::JSValue ocValue = frame->script().executeScriptInWorldIgnoringException(
            mainThreadNormalWorldSingleton(),
            "(() => { const oc = new OffscreenCanvas(16, 16); oc.getContext('2d'); return oc; })()"_s,
            JSC::SourceTaintedOrigin::Untainted);
        auto* offscreen = JSOffscreenCanvas::toWrapped(vm, ocValue);
        ASSERT_NE(offscreen, nullptr);
        auto* offscreenContext = offscreen->renderingContext();
        ASSERT_NE(offscreenContext, nullptr);
        EXPECT_FALSE(GCMemberTraits<CanvasRenderingContext>::isGCObject(*offscreenContext));
        unsigned refsBefore = offscreen->refCount();
        GCMemberTraits<CanvasRenderingContext>::ref(*offscreenContext);
        EXPECT_EQ(offscreen->refCount(), refsBefore + 1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
        GCMemberTraits<CanvasRenderingContext>::deref(*offscreenContext);
        EXPECT_EQ(offscreen->refCount(), refsBefore);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    }

    collectAndSweep(vm);
}

NEVER_INLINE static void allocateYoungTestObjectInSlot(GCPersistent<GCTestObject>& slot, WeakPtr<GCTestObject>& weak, uint64_t id)
{
    auto& object = GCTestObject::create(makeString("churn-"_s, id));
    weak = object;
    slot = &object;
}

TEST(GCDOM, GCPersistentSetExactBoundariesAndHeavyMultiBlockChurn)
{
    mainThreadVM();
    RefPtr vm = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder lock(*vm);
        initializeWorkerDOMVMForTesting(*vm);
        GCDOMVMScope scope(*vm);
        auto& heap = gcDOMHeap(*vm);

        constexpr unsigned capacity = GCPersistentBlock::capacity;
        constexpr unsigned watermark = GCPersistentSet::s_reAdmissionWatermark;
        static_assert(watermark == 64);

        {
            Vector<GCPersistent<GCTestObject>> slots;
            slots.reserveInitialCapacity(capacity + 1);
            auto* anchor = &GCTestObject::create("boundary-anchor"_s);

            for (unsigned i = 0; i < capacity - 1; ++i)
                slots.append(anchor);
            EXPECT_EQ(heap.livePersistentCount(), capacity - 1);
            EXPECT_EQ(heap.persistentBlockCountForTesting(), 1u);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);

            slots.append(anchor);
            EXPECT_EQ(heap.livePersistentCount(), capacity);
            EXPECT_EQ(heap.persistentBlockCountForTesting(), 1u);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);

            slots.append(anchor);
            EXPECT_EQ(heap.livePersistentCount(), capacity + 1);
            EXPECT_EQ(heap.persistentBlockCountForTesting(), 2u);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);

            slots[capacity].clear();
            EXPECT_EQ(heap.livePersistentCount(), capacity);
            EXPECT_EQ(heap.persistentBlockCountForTesting(), 2u);
            slots[capacity] = anchor;
            EXPECT_EQ(heap.livePersistentCount(), capacity + 1);
            EXPECT_EQ(heap.persistentBlockCountForTesting(), 2u);

            collectAndSweep(*vm);
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);

            for (unsigned i = 0; i < 63; ++i)
                slots[i].clear();
            EXPECT_EQ(heap.livePersistentCount(), capacity + 1 - 63);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);

            slots[63].clear();
            EXPECT_EQ(heap.livePersistentCount(), capacity + 1 - 64);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 1u);

            slots[64].clear();
            EXPECT_EQ(heap.livePersistentCount(), capacity + 1 - 65);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 1u);

            WeakPtr<GCTestObject> youngWeak;
            allocateYoungTestObjectInSlot(slots[65], youngWeak, 999999);
            EXPECT_EQ(heap.livePersistentCount(), capacity + 1 - 65);
            if (!JSC::Options::slowPathAllocsBetweenGCs())
                EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 1u);
            clobberStack();
            vm->heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
            ASSERT_EQ(youngWeak.get(), slots[65].get());
            EXPECT_EQ(youngWeak->name(), "churn-999999"_s);

            slots.clear();
            EXPECT_EQ(heap.livePersistentCount(), 0u);
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);
            EXPECT_FALSE(heap.hasSparePersistentBlockForTesting());
            EXPECT_LE(heap.persistentBlockCountForTesting(), 1u);
            gcKeepAliveHere(anchor);
        }

        {
            constexpr unsigned poolSize = 22500;
            static_assert(poolSize > 15000);
            static_assert(poolSize > 10 * capacity);

            Vector<GCPersistent<GCTestObject>> slots(poolSize);
            Vector<WeakPtr<GCTestObject>> weaks(poolSize);
            Vector<uint64_t> ids(poolSize);

            uint64_t nextId = 1;
            size_t expectedLive = 0;

            for (unsigned i = 0; i < poolSize; ++i) {
                uint64_t id = nextId++;
                ids[i] = id;
                allocateYoungTestObjectInSlot(slots[i], weaks[i], id);
                ++expectedLive;
            }
            EXPECT_EQ(heap.livePersistentCount(), expectedLive);
            EXPECT_GE(heap.persistentBlockCountForTesting(), 11u);

            clobberStack();
            vm->heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
            EXPECT_EQ(heap.livePersistentCount(), expectedLive);
            for (unsigned i = 0; i < poolSize; ++i) {
                ASSERT_EQ(weaks[i].get(), slots[i].get());
                ASSERT_EQ(slots[i]->name(), makeString("churn-"_s, ids[i]));
            }

            clobberStack();
            collectAndSweep(*vm);
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
            for (unsigned i = 0; i < poolSize; ++i)
                ASSERT_EQ(weaks[i].get(), slots[i].get());

            uint64_t rngState = 0x5EED1234ABCD9876ULL;
            auto nextRand = [&] -> uint64_t {
                rngState ^= rngState << 13;
                rngState ^= rngState >> 7;
                rngState ^= rngState << 17;
                return rngState;
            };

            constexpr unsigned churnRounds = 24;
            constexpr unsigned opsPerRound = 1500;
            for (unsigned round = 0; round < churnRounds; ++round) {
                for (unsigned op = 0; op < opsPerRound; ++op) {
                    unsigned idx = static_cast<unsigned>(nextRand() % poolSize);
                    unsigned action = static_cast<unsigned>(nextRand() % 5);
                    if (!action) {
                        if (slots[idx]) {
                            slots[idx].clear();
                            weaks[idx] = nullptr;
                            ids[idx] = 0;
                            --expectedLive;
                        }
                    } else if (action == 1 || action == 2) {
                        bool wasEmpty = !slots[idx];
                        uint64_t id = nextId++;
                        ids[idx] = id;
                        allocateYoungTestObjectInSlot(slots[idx], weaks[idx], id);
                        if (wasEmpty)
                            ++expectedLive;
                    } else if (action == 3) {
                        unsigned src = static_cast<unsigned>(nextRand() % poolSize);
                        if (slots[src] && src != idx) {
                            bool wasEmpty = !slots[idx];
                            slots[idx] = slots[src];
                            weaks[idx] = weaks[src];
                            ids[idx] = ids[src];
                            if (wasEmpty)
                                ++expectedLive;
                        }
                    } else {
                        unsigned other = static_cast<unsigned>(nextRand() % poolSize);
                        slots[idx].swap(slots[other]);
                        std::swap(weaks[idx], weaks[other]);
                        std::swap(ids[idx], ids[other]);
                    }
                }
                ASSERT_EQ(heap.livePersistentCount(), expectedLive);

                clobberStack();
                if (!(round % 2))
                    vm->heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
                else
                    collectAndSweep(*vm);

                ASSERT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
                ASSERT_EQ(heap.livePersistentCount(), expectedLive);

                for (unsigned i = 0; i < poolSize; ++i) {
                    if (!slots[i])
                        continue;
                    ASSERT_EQ(weaks[i].get(), slots[i].get());
                    ASSERT_EQ(slots[i]->name(), makeString("churn-"_s, ids[i]));
                }
            }

            Vector<unsigned> drainOrder;
            drainOrder.reserveInitialCapacity(poolSize);
            for (unsigned i = 0; i < poolSize; ++i)
                drainOrder.append(i);
            for (unsigned i = poolSize - 1; i > 0; --i)
                std::swap(drainOrder[i], drainOrder[static_cast<unsigned>(nextRand() % (i + 1))]);

            for (unsigned idx : drainOrder) {
                if (slots[idx]) {
                    slots[idx].clear();
                    --expectedLive;
                }
            }
            EXPECT_EQ(expectedLive, 0u);
            EXPECT_EQ(heap.livePersistentCount(), 0u);
            EXPECT_EQ(heap.persistentDirtyBlockCountForTesting(), 0u);
            EXPECT_EQ(heap.persistentAvailableBlockCountForTesting(), 0u);
            EXPECT_FALSE(heap.hasSparePersistentBlockForTesting());
            EXPECT_LE(heap.persistentBlockCountForTesting(), 1u);
        }

        clobberStack();
        collectAndSweep(*vm);
        EXPECT_TRUE(heap.releasePersistentsBeforeVMDestruction());
        vm = nullptr;
    }
}

NEVER_INLINE static void allocateYoungMainThreadEvent(GCPersistent<Event>& slot, const AtomString& type)
{
    auto& event = Event::create(type, Event::CanBubble::No, Event::IsCancelable::No);
    slot = &event;
}

NEVER_INLINE static void allocateUnpinnedWorkerEvents(const AtomString& type, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        UNUSED_VARIABLE(Event::create(type, Event::CanBubble::No, Event::IsCancelable::No));
}

TEST(GCDOM, ConcurrentWorkerAndMainThreadUnpinnedAllocationAndPersistentIsolation)
{
    auto& mainVM = mainThreadVM();
    auto& mainHeap = gcDOMHeap(mainVM);

    constexpr unsigned workerCount = 4;
    constexpr unsigned workerRounds = 8;

    std::atomic<unsigned> readyWorkers { 0 };
    std::atomic<unsigned> finishedWorkers { 0 };
    std::atomic<bool> startFlag { false };
    std::atomic<unsigned> workerFailures { 0 };

    Vector<Ref<Thread>> workers;
    workers.reserveInitialCapacity(workerCount);
    for (unsigned w = 0; w < workerCount; ++w) {
        workers.append(Thread::create("GCDOM concurrent stress worker"_s, [&, workerIndex = w] {
            RefPtr workerVM = JSC::VM::create(JSC::HeapType::Small);
            {
                JSC::JSLockHolder lock(*workerVM);
                initializeWorkerDOMVMForTesting(*workerVM);
                setThreadDefaultDOMVM(workerVM.get());
                auto& workerHeap = gcDOMHeap(*workerVM);
                AtomString workerEventType { makeString("worker-ev-"_s, workerIndex) };
                AtomString workerOverwriteType { makeString("worker-ow-"_s, workerIndex) };

                readyWorkers.fetch_add(1, std::memory_order_acq_rel);
                while (!startFlag.load(std::memory_order_acquire))
                    Thread::yield();

                for (unsigned round = 0; round < workerRounds; ++round) {
                    allocateUnpinnedWorkerEvents(workerEventType, 300);

                    Vector<GCPersistent<Event>> eventPersistents;
                    Vector<GCPersistent<GCTestEventTarget>> targetPersistents;
                    Vector<WeakPtr<EventTarget, WeakPtrImplWithEventTargetData>> targetWeaks;
                    eventPersistents.reserveInitialCapacity(150);
                    targetPersistents.reserveInitialCapacity(50);
                    targetWeaks.reserveInitialCapacity(50);

                    for (unsigned i = 0; i < 150; ++i)
                        eventPersistents.append(&Event::create(workerEventType, Event::CanBubble::No, Event::IsCancelable::No));
                    for (unsigned i = 0; i < 50; ++i) {
                        auto& target = GCTestEventTarget::create(makeString("w"_s, workerIndex, "-r"_s, round, "-t"_s, i));
                        targetWeaks.append(target);
                        targetPersistents.append(&target);
                    }

                    if (workerHeap.livePersistentCount() != 200u)
                        workerFailures.fetch_add(1, std::memory_order_relaxed);

                    clobberStack();
                    workerVM->heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);

                    for (unsigned i = 0; i < 50; ++i)
                        allocateYoungMainThreadEvent(eventPersistents[i], workerOverwriteType);
                    if (workerHeap.livePersistentCount() != 200u)
                        workerFailures.fetch_add(1, std::memory_order_relaxed);

                    clobberStack();
                    workerVM->heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
                    clobberStack();
                    collectAndSweep(*workerVM);

                    for (unsigned i = 0; i < 50; ++i) {
                        if (eventPersistents[i]->type() != workerOverwriteType)
                            workerFailures.fetch_add(1, std::memory_order_relaxed);
                        if (targetWeaks[i].get() != targetPersistents[i].get())
                            workerFailures.fetch_add(1, std::memory_order_relaxed);
                    }
                    for (unsigned i = 50; i < 150; ++i) {
                        if (eventPersistents[i]->type() != workerEventType)
                            workerFailures.fetch_add(1, std::memory_order_relaxed);
                    }

                    eventPersistents.clear();
                    targetPersistents.clear();
                    if (workerHeap.livePersistentCount() != 0u)
                        workerFailures.fetch_add(1, std::memory_order_relaxed);
                }

                clobberStack();
                collectAndSweep(*workerVM);
                if (!workerHeap.releasePersistentsBeforeVMDestruction())
                    workerFailures.fetch_add(1, std::memory_order_relaxed);
                workerVM = nullptr;
            }
            setThreadDefaultDOMVM(nullptr);
            finishedWorkers.fetch_add(1, std::memory_order_acq_rel);
        }));
    }

    while (readyWorkers.load(std::memory_order_acquire) < workerCount)
        Thread::yield();

    {
        JSC::JSLockHolder mainLock(mainVM);
        TestPin document = createDocument();
        collectAndSweep(mainVM);
        size_t mainBase = mainHeap.livePersistentCount();
        AtomString mainEventType { "main-ev"_s };
        AtomString mainOverwriteType { "main-ow"_s };

        startFlag.store(true, std::memory_order_release);

        unsigned mainRounds = 0;
        while (mainRounds < workerRounds || finishedWorkers.load(std::memory_order_acquire) < workerCount) {
            for (unsigned i = 0; i < 300; ++i) {
                UNUSED_VARIABLE(HTMLDivElement::create(document));
                UNUSED_VARIABLE(Event::create(mainEventType, Event::CanBubble::No, Event::IsCancelable::No));
            }

            Vector<GCPersistent<Node>> nodePersistents;
            Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> nodeWeaks;
            Vector<GCPersistent<Event>> eventPersistents;
            nodePersistents.reserveInitialCapacity(100);
            nodeWeaks.reserveInitialCapacity(100);
            eventPersistents.reserveInitialCapacity(100);

            for (unsigned i = 0; i < 100; ++i) {
                auto& div = HTMLDivElement::create(document);
                nodeWeaks.append(div);
                nodePersistents.append(&div);
                eventPersistents.append(&Event::create(mainEventType, Event::CanBubble::No, Event::IsCancelable::No));
            }
            EXPECT_EQ(mainHeap.livePersistentCount(), mainBase + 200);

            clobberStack();
            mainVM.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);

            for (unsigned i = 0; i < 40; ++i) {
                allocateYoungPersistentNode(document, nodePersistents[i], nodeWeaks[i]);
                allocateYoungMainThreadEvent(eventPersistents[i], mainOverwriteType);
            }
            EXPECT_EQ(mainHeap.livePersistentCount(), mainBase + 200);

            clobberStack();
            mainVM.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
            clobberStack();
            collectAndSweep(mainVM);

            for (unsigned i = 0; i < 100; ++i)
                EXPECT_EQ(nodeWeaks[i].get(), nodePersistents[i].get());
            for (unsigned i = 0; i < 40; ++i)
                EXPECT_EQ(eventPersistents[i]->type(), mainOverwriteType);
            for (unsigned i = 40; i < 100; ++i)
                EXPECT_EQ(eventPersistents[i]->type(), mainEventType);

            nodePersistents.clear();
            eventPersistents.clear();
            EXPECT_EQ(mainHeap.livePersistentCount(), mainBase);
            ++mainRounds;
        }
    }

    for (auto& worker : workers)
        worker->waitForCompletion();

    EXPECT_EQ(workerFailures.load(std::memory_order_relaxed), 0u);
}

TEST(GCDOM, GCPersistentHashTableDeletedCopyAssignAndDynamicStress)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    TestPin document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    size_t persistentBase = heap.livePersistentCount();

    {
        auto& div1 = HTMLDivElement::create(document);
        auto& div2 = HTMLDivElement::create(document);

        GCPersistent<Node> deleted(WTF::HashTableDeletedValue);
        EXPECT_TRUE(deleted.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        GCPersistent<Node> empty;
        empty = deleted;
        EXPECT_TRUE(empty.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        GCPersistent<Node> populated { &div1 };
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
        populated = deleted;
        EXPECT_TRUE(populated.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        populated = deleted;
        EXPECT_TRUE(populated.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        GCPersistent<Node> live { &div2 };
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
        populated = live;
        EXPECT_FALSE(populated.isHashTableDeletedValue());
        EXPECT_EQ(populated.get(), &div2);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        GCPersistent<Node> deletedMoveSrc(WTF::HashTableDeletedValue);
        populated = WTF::move(deletedMoveSrc);
        EXPECT_TRUE(populated.isHashTableDeletedValue());
        EXPECT_TRUE(deletedMoveSrc.isHashTableEmptyValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        GCPersistent<Node> nullA;
        populated = nullA;
        EXPECT_FALSE(populated.isHashTableDeletedValue());
        EXPECT_TRUE(populated.isHashTableEmptyValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        GCPersistent<Node> nullB;
        nullA = nullB;
        nullA = WTF::move(nullB);
        nullA = nullptr;
        nullA = static_cast<Node*>(nullptr);
        nullA.clear();
        nullA.swap(nullA);
        EXPECT_TRUE(nullA.isHashTableEmptyValue());

        live.swap(live);
        EXPECT_EQ(live.get(), &div2);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        deleted.swap(deleted);
        EXPECT_TRUE(deleted.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
    }
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);

    {
        auto& div = HTMLDivElement::create(document);
        GCPersistent<EventTarget> deletedET(WTF::HashTableDeletedValue);

        bool rcDestroyed = false;
        GCPersistent<EventTarget> etSlot;
        {
            Ref rc = RefCountedTestEventTarget::create(document, [&] {
                rcDestroyed = true;
            });
            etSlot = rc.ptr();
            EXPECT_EQ(heap.livePersistentCount(), persistentBase);
        }
        EXPECT_FALSE(rcDestroyed);

        etSlot = deletedET;
        EXPECT_TRUE(rcDestroyed);
        EXPECT_TRUE(etSlot.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        GCPersistent<EventTarget> gcET { &div };
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
        etSlot = gcET;
        EXPECT_FALSE(etSlot.isHashTableDeletedValue());
        EXPECT_EQ(etSlot.get(), &div);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 2);

        etSlot = deletedET;
        EXPECT_TRUE(etSlot.isHashTableDeletedValue());
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);

        gcET.swap(gcET);
        EXPECT_EQ(gcET.get(), &div);
        deletedET.swap(deletedET);
        EXPECT_TRUE(deletedET.isHashTableDeletedValue());
        GCPersistent<EventTarget> nullET1;
        GCPersistent<EventTarget> nullET2;
        nullET1 = nullET2;
        nullET1 = nullptr;
        nullET1.swap(nullET1);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase + 1);
    }
    EXPECT_EQ(heap.livePersistentCount(), persistentBase);

    {
        constexpr unsigned slotCount = 200;
        Vector<GCPersistent<EventTarget>> slots(slotCount);
        Vector<GCWeak<EventTarget, WeakPtrImplWithEventTargetData>> gcWeaks(slotCount);
        Vector<bool> isGCTarget(slotCount);
        isGCTarget.fill(false);
        unsigned liveRefCountedTargets = 0;
        size_t expectedGCSlots = 0;

        uint64_t rngState = 0xD1A4C5B6E7F89012ULL;
        auto nextRand = [&] -> uint64_t {
            rngState ^= rngState << 13;
            rngState ^= rngState >> 7;
            rngState ^= rngState << 17;
            return rngState;
        };

        GCPersistent<EventTarget> deletedSentinel(WTF::HashTableDeletedValue);
        for (unsigned round = 0; round < 12; ++round) {
            for (unsigned i = 0; i < slotCount; ++i) {
                unsigned mode = static_cast<unsigned>(nextRand() % 5);
                if (isGCTarget[i]) {
                    --expectedGCSlots;
                    isGCTarget[i] = false;
                    gcWeaks[i] = nullptr;
                }
                if (!mode) {
                    auto& div = HTMLDivElement::create(document);
                    slots[i] = &div;
                    gcWeaks[i] = div;
                    isGCTarget[i] = true;
                    ++expectedGCSlots;
                } else if (mode == 1) {
                    auto& et = GCTestEventTarget::create(makeString("dyn-et-"_s, round, "-"_s, i));
                    slots[i] = &et;
                    gcWeaks[i] = et;
                    isGCTarget[i] = true;
                    ++expectedGCSlots;
                } else if (mode == 2) {
                    ++liveRefCountedTargets;
                    Ref rc = RefCountedTestEventTarget::create(document, [&] {
                        --liveRefCountedTargets;
                    });
                    slots[i] = rc.ptr();
                } else if (mode == 3)
                    slots[i] = nullptr;
                else
                    slots[i] = deletedSentinel;
            }
            ASSERT_EQ(heap.livePersistentCount(), persistentBase + expectedGCSlots);

            clobberStack();
            if (!(round % 2))
                vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
            else
                collectAndSweep(vm);

            ASSERT_EQ(heap.livePersistentCount(), persistentBase + expectedGCSlots);
            for (unsigned i = 0; i < slotCount; ++i) {
                if (isGCTarget[i])
                    ASSERT_EQ(gcWeaks[i].get(), slots[i].get());
            }
        }

        slots.clear();
        EXPECT_EQ(liveRefCountedTargets, 0u);
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);
    }

    {
        constexpr unsigned ctxCount = 48;
        Vector<GCPersistent<ScriptExecutionContext>> contexts(ctxCount);
        Vector<GCWeak<Node, WeakPtrImplWithEventTargetData>> docWeaks(ctxCount);
        Vector<bool> hasDoc(ctxCount);
        hasDoc.fill(false);
        size_t expectedDocSlots = 0;
        GCPersistent<ScriptExecutionContext> deletedCtx(WTF::HashTableDeletedValue);

        for (unsigned round = 0; round < 6; ++round) {
            for (unsigned i = 0; i < ctxCount; ++i) {
                unsigned mode = (round + i) % 4;
                if (hasDoc[i]) {
                    --expectedDocSlots;
                    hasDoc[i] = false;
                    docWeaks[i] = nullptr;
                }
                if (mode <= 1) {
                    allocateYoungPersistentDocument(contexts[i], docWeaks[i]);
                    hasDoc[i] = true;
                    ++expectedDocSlots;
                } else if (mode == 2)
                    contexts[i] = nullptr;
                else
                    contexts[i] = deletedCtx;
            }
            ASSERT_EQ(heap.livePersistentCount(), persistentBase + expectedDocSlots);

            clobberStack();
            if (!(round % 2))
                vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
            else
                collectAndSweep(vm);

            for (unsigned i = 0; i < ctxCount; ++i) {
                if (hasDoc[i])
                    ASSERT_EQ(docWeaks[i].get(), downcast<Document>(contexts[i].get()));
            }
        }

        contexts.clear();
        EXPECT_EQ(heap.livePersistentCount(), persistentBase);

        clobberStack();
        collectAndSweep(vm);
        unsigned collectedDocs = 0;
        for (unsigned i = 0; i < ctxCount; ++i) {
            if (hasDoc[i])
                collectedDocs += docWeaks[i].isNull();
        }
        EXPECT_GE(collectedDocs, expectedDocSlots > conservativeSlack ? expectedDocSlots - conservativeSlack : 0u);
    }

    EXPECT_EQ(heap.livePersistentCount(), persistentBase);
}

template<typename Function>
static void runAllocationBenchmark(ASCIILiteral name, unsigned count, unsigned rounds, const Function& allocate)
{
    allocate(count);
    Vector<double> nanosecondsPerObject;
    for (unsigned round = 0; round < rounds; ++round) {
        auto start = MonotonicTime::now();
        allocate(count);
        nanosecondsPerObject.append((MonotonicTime::now() - start).nanoseconds() / count);
    }
    std::ranges::sort(nanosecondsPerObject);
    SAFE_PRINTF("GCDOMBenchmark %s: median %.2f ns, min %.2f ns per object (%u rounds of %u)\n", name, nanosecondsPerObject[rounds / 2], nanosecondsPerObject[0], rounds, count);
}

TEST(GCDOMBenchmark, DISABLED_Allocation)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    AtomString type { "benchmark"_s };
    runAllocationBenchmark("Event::create"_s, 200000, 15, [&](unsigned count) {
        allocateEventsForBenchmark(type, count);
    });
    runAllocationBenchmark("GCTestObject::create"_s, 200000, 15, [](unsigned count) {
        allocateTestObjectsForBenchmark(count);
    });
    collectAndSweep(vm);
}

} // namespace TestWebKitAPI
