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
#include <JavaScriptCore/AbstractSlotVisitor.h>
#include <JavaScriptCore/DeferGCInlines.h>
#include <JavaScriptCore/InitializeThreading.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSLock.h>
#include <JavaScriptCore/Options.h>
#include <JavaScriptCore/VM.h>
#include <WebCore/CommonVM.h>
#include <WebCore/DocumentInlines.h>
#include <WebCore/Event.h>
#include <WebCore/GCAllocation.h>
#include <WebCore/GCDOMHeap.h>
#include <WebCore/GCFinalization.h>
#include <WebCore/HTMLBodyElement.h>
#include <WebCore/HTMLDivElement.h>
#include <WebCore/HTMLHtmlElement.h>
#include <WebCore/HTMLNames.h>
#include <WebCore/NodeInlines.h>
#include <WebCore/NodeLink.h>
#include <WebCore/ProcessWarming.h>
#include <WebCore/Settings.h>
#include <WebCoreTestSupport/GCTestEventTarget.h>
#include <WebCoreTestSupport/GCTestObject.h>
#include <wtf/CheckedPtr.h>
#include <wtf/HashSet.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RetainPtr.h>
#include <wtf/SetForScope.h>
#include <wtf/Threading.h>
#include <wtf/WeakPtr.h>

#if ASAN_ENABLED
#include <sanitizer/asan_interface.h>
#endif

// GC DOM Phase 1 (item B) runtime tests. They are meaningful under the GC stress options too:
//   JSC_slowPathAllocsBetweenGCs=97 JSC_sweepSynchronously=1 JSC_forceGCSlowPaths=1
//   JSC_scribbleFreeCells=1 JSC_verifyGC=1 (Debug: JSC_verifyEmbedderTracing=1)
// Conservative stack scanning can keep a dead object alive, so liveness checks allow a little slack.

namespace TestWebKitAPI {

using namespace WebCore;

static constexpr unsigned conservativeSlack = 3;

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

// Overwrites the part of the stack the helpers below used, so that dead pointers they left
// behind are not found by the conservative scan.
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

NEVER_INLINE static void createPinnedObjects(Vector<Ref<GCTestObject>>& pins, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        pins.append(GCTestObject::create(makeString("pinned"_s, i)));
}

TEST(GCDOM, PinAndUnpinAcrossFullCollection)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();

    Vector<Ref<GCTestObject>> pins;
    createPinnedObjects(pins, 100);
    createUnpinnedObjects(100);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_GE(GCTestObject::liveCount(), base + 100);
    EXPECT_LE(GCTestObject::liveCount(), base + 100 + conservativeSlack);
    for (unsigned i = 0; i < pins.size(); ++i)
        EXPECT_EQ(pins[i]->name(), makeString("pinned"_s, i));

    unsigned pinnedTestObjects = 0;
    for (auto& [name, count] : gcDOMHeap(vm).pinnedObjectsForTesting()) {
        if (name == "GCTestObject"_s) {
            ++pinnedTestObjects;
            EXPECT_EQ(count, 1u);
        }
    }
    EXPECT_GE(pinnedTestObjects, 100u);

    // A second ref, then unpin everything.
    Ref extra = pins[0].get();
    EXPECT_EQ(extra->refCount(), 2u);
    pins.clear();
    EXPECT_TRUE(extra->hasOneRef());
    clobberStack();
    collectAndSweep(vm);
    EXPECT_LE(GCTestObject::liveCount(), base + 1 + conservativeSlack);
    EXPECT_EQ(extra->name(), "pinned0"_s);

    // Zero-count entries leave the pin list; 0 -> 1 re-adds.
    extra->deref();
    collectAndSweep(vm);
    extra->ref();
    collectAndSweep(vm);
    EXPECT_EQ(extra->name(), "pinned0"_s);
}

NEVER_INLINE static void createWeaklyHeldObjects(Vector<WeakPtr<GCTestObject>>& weakPtrs, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        Ref object = GCTestObject::create();
        weakPtrs.append(object.get());
    }
}

TEST(GCDOM, WeakPointersClearedBeforeSweep)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);

    Ref pinned = GCTestObject::create("pinned"_s);
    WeakPtr<GCTestObject> weakToPinned = pinned.get();
    Vector<WeakPtr<GCTestObject>> weakPtrs;
    createWeaklyHeldObjects(weakPtrs, 50);
    clobberStack();

    // No sweep: the dead objects are intact, but their WeakPtrs must already read null (D8).
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    unsigned cleared = 0;
    for (auto& weakPtr : weakPtrs) {
        if (!weakPtr)
            ++cleared;
    }
    EXPECT_GE(cleared, 50 - conservativeSlack);
    EXPECT_EQ(weakToPinned.get(), pinned.ptr());

    // A GC object's WeakPtr member to another GC object.
    pinned->setWeakTarget(GCTestObject::create("target"_s));
    clobberStack();
    collectAndSweep(vm);
    if (auto* target = pinned->weakTarget())
        EXPECT_EQ(target->name(), "target"_s); // kept by the conservative scan
    else
        SUCCEED();
}

NEVER_INLINE static void createHolderWithGCEventTarget(unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        Ref holder = GCTestObject::create();
        holder->setGcEventTarget(GCTestEventTarget::create());
    }
}

#if ASAN_ENABLED
// INTERFACE-CHANGES P4-XA: with ASan a swept GC DOM object is poisoned (cell + 16 to the end of its cell) until
// the cell is allocated again; the JS header stays accessible for JSC's zap word and free list. (A block that
// becomes empty is freed or stolen by another directory: freed, ASan poisons all of it; stolen, JSC unpoisons it.)
NEVER_INLINE static void createObjectsAndRecordAddresses(Vector<WeakPtr<GCTestObject>>& weakPtrs, Vector<const GCTestObject*>& addresses, unsigned count, Vector<Ref<GCTestObject>>* pinEveryTenth = nullptr)
{
    for (unsigned i = 0; i < count; ++i) {
        Ref object = GCTestObject::create(makeString("dead"_s, i));
        if (pinEveryTenth && !(i % 10)) {
            pinEveryTenth->append(object.copyRef());
            continue;
        }
        weakPtrs.append(object.get());
        addresses.append(object.ptr());
    }
}

TEST(GCDOM, ASanPoisonsSweptObjectsUntilReallocated)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);

    // The pinned tenth keeps the objects' blocks in use, so they are neither freed nor stolen.
    Vector<Ref<GCTestObject>> blockKeepers;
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
            continue; // kept by the conservative scan
        auto* body = const_cast<GCTestObject*>(addresses[i]);
        auto* header = std::bit_cast<char*>(body) - 16;
        EXPECT_TRUE(__asan_address_is_poisoned(body));
        EXPECT_TRUE(__asan_address_is_poisoned(std::bit_cast<char*>(body) + sizeof(GCTestObject) - 1));
        EXPECT_FALSE(__asan_region_is_poisoned(header, 16));
        ++poisoned;
    }
    EXPECT_GE(poisoned, 99 - conservativeSlack);

    // New objects reuse the swept cells and are accessible.
    Vector<Ref<GCTestObject>> pins;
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

    // Leave no conservatively kept objects for the next test's baseline.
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
        // At least one of them was collected (conservativeSlack); reading its name is a use after poison.
        for (auto* object : objects)
            EXPECT_FALSE(object->name().isNull());
    }, "use-after-poison");
}

TEST(GCDOMDeathTest, ASanReportsReleaseOfPinOnSweptObject)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    ASSERT_DEATH_IF_SUPPORTED({
        auto& vm = mainThreadVM();
        JSC::JSLockHolder lock(vm);
        Vector<WeakPtr<GCTestObject>> weakPtrs;
        Vector<const GCTestObject*> objects;
        createObjectsAndRecordAddresses(weakPtrs, objects, 16);
        clobberStack();
        // The GC finds them dead; a pin taken after that (a GCOwnedRef to a dead owner, a registry walk) does not
        // keep the cell, and its release at the end of this scope writes to the swept object.
        vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
        Vector<Ref<const GCTestObject>> latePins;
        for (auto* object : objects)
            latePins.append(*object);
        vm.heap.assertIsAccessHolder();
        vm.heap.sweepSynchronously();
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

    // Traced: a pinned holder keeps its GC EventTarget alive.
    Ref holder = GCTestObject::create();
    holder->setGcEventTarget(GCTestEventTarget::create("kept"_s));
    EXPECT_TRUE(holder->gcEventTarget());
    EXPECT_FALSE(holder->eventTargetNode());
    clobberStack();
    collectAndSweep(vm);
    ASSERT_TRUE(holder->gcEventTarget());
    EXPECT_EQ(holder->gcEventTarget()->name(), "kept"_s);

    // Holder and referent die in the same cycle: the holder's destructor runs at sweep, possibly
    // after its referent was swept (scribbleFreeCells), and must not read it.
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
    holder.setStrongTarget(GCTestObject::create("strong"_s));
}

TEST(GCDOM, GCMemberAndVectorTraceGCReferents)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();

    Ref holder = GCTestObject::create();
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
    // child(count - 1), ..., child1, child0, each inserted at the front.
    for (unsigned i = 0; i < count; ++i)
        holder.insertChild(0, GCTestObject::create(makeString("child"_s, i)));
}

// Returns the removed child (child8), with no reference to it left in the caller's frame.
NEVER_INLINE static WeakPtr<GCTestObject> rearrangeChildren(GCTestObject& holder)
{
    holder.moveChild(0, 9); // child9 to the end: child8, ..., child0, child9.
    holder.moveChild(8, 0); // child0 to the front: child0, child8, ..., child1, child9.
    WeakPtr removedChild = *holder.childAt(1);
    holder.removeChildAt(1); // child8.
    return removedChild;
}

// GCMemberVector::insert(), removeAt(), moveTo() and find() (INTERFACE-CHANGES P5-L1T): inserted referents are traced,
// moved ones stay traced, removed ones are released.
TEST(GCDOM, GCMemberVectorInsertRemoveAndMove)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();

    Ref holder = GCTestObject::create();
    insertGarbageChildren(holder, 10);
    auto removedChild = rearrangeChildren(holder);
    clobberStack();
    collectAndSweep(vm);
    // Objects of earlier tests that the conservative scan kept may die here too: count from above only.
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
    holder.setStrongTarget(GCTestObject::create(makeString("strong"_s, iteration)));
    holder.appendChild(GCTestObject::create(makeString("child"_s, iteration)));
    if (!(iteration % 50))
        holder.clearChildren();
    if (auto* target = holder.strongTarget())
        target->setStrongTarget(GCTestObject::create(makeString("grandchild"_s, iteration)));
}

// Run with JSC_verifyGC=1 JSC_collectContinuously=1 (or the GC stress set): a missed barrier
// leaves a reachable cell unmarked, which verifyGC reports and the name checks catch.
TEST(GCDOM, BarrieredStoresWhileCollecting)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref holder = GCTestObject::create("holder"_s);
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

static Ref<Document> createDocument()
{
    ProcessWarming::initializeNames();
    auto settings = Settings::create(nullptr);
    Ref document = Document::create(settings.get(), aboutBlankURL());
    Ref documentElement = HTMLHtmlElement::create(document);
    document->appendChild(documentElement);
    Ref body = HTMLBodyElement::create(document);
    documentElement->appendChild(body);
    return document;
}

TEST(GCDOM, ConditionalRootIsNotRootedWhenUnexposed)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref document = createDocument();
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();
    auto conditionalBefore = gcDOMHeap(vm).conditionalListSizeForTesting();

    // Only exposed cells register for conditional reachability, so an unexposed holder of a
    // connected node dies like any other unreferenced object.
    {
        Ref holder = GCTestObject::create();
        holder->setNode(document->body());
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
        Ref object = GCTestObject::create();
        GCSweepScope scope(gcCell(object.get()));
        GCTestObject::create(); // RELEASE_ASSERT: no GC allocation in a GC destructor (D11).
    }, "");
}

// P3XW: no GC allocation at sweep time, of any type. JSC's allocator slow path RELEASE_ASSERTs inside a
// sweep, so an allocation of another type crashes whenever its free list is empty; the check makes that
// deterministic (Debug, --gc-stress, WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION=1).
TEST(GCDOMDeathTest, AllocationOfAnotherTypeAtSweepTimeCrashesWhenChecked)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    // The threadsafe style re-runs the test in a new process, which reads the variable.
    setenv("WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION", "1", 1);
    ASSERT_DEATH_IF_SUPPORTED({
        auto& vm = mainThreadVM();
        JSC::JSLockHolder lock(vm);
        Ref object = GCTestObject::create();
        GCSweepScope scope(gcCell(object.get()));
        GCTestEventTarget::create();
    }, "");
    unsetenv("WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION");
}

// At sweep time deferUntilAfterSweep() queues the work for the run loop; otherwise it runs it right away.
TEST(GCDOM, DeferUntilAfterSweepAtSweepTime)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    EXPECT_FALSE(isAtSweepTime());
    bool didRun = false;
    deferUntilAfterSweep([&] { didRun = true; });
    EXPECT_TRUE(didRun);

    didRun = false;
    Ref object = GCTestObject::create();
    {
        GCSweepScope scope(gcCell(object.get()));
        EXPECT_TRUE(isAtSweepTime());
        deferUntilAfterSweep([&] { didRun = true; });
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

            Vector<Ref<GCTestObject>> pins;
            createPinnedObjects(pins, 30);
            createUnpinnedObjects(30);
            for (unsigned i = 0; i < 10; ++i)
                pins[i]->appendChild(pins[i + 10].get());
            vm->heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
            vm->heap.assertIsAccessHolder();
            vm->heap.sweepSynchronously();
            liveBeforeTeardown = GCTestObject::liveCount();

            // Release the pins before the VM goes away, as WorkerOrWorkletThread does (spec §3.6).
            pins.clear();
            vm = nullptr; // The last ref is the lock holder's.
        }
        setThreadDefaultDOMVM(nullptr);
        liveAfterTeardown = GCTestObject::liveCount();
    })->waitForCompletion();

    EXPECT_GE(liveBeforeTeardown, base + 30);
    // VM shutdown destroys every remaining GC object of that VM.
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
            Ref object = GCTestObject::create();
            EXPECT_EQ(gcCell(object.get())->heap(), &otherVM->heap);
        }
        EXPECT_EQ(&currentThreadDOMVM(), &vm);
        otherVM = nullptr;
    }
}

// MARK: - GC DOM Phase 3 runtime prework (phase3-spec §15.1 R)

NEVER_INLINE static void relinkToNewObject(GCTestObject& holder, unsigned iteration)
{
    holder.setLink(GCTestObject::create(makeString("linked"_s, iteration)).ptr());
}

// R1: GCLink, the GC-mode representation of NodeLink, is traced and barriered.
TEST(GCDOM, GCLinkIsTracedAndBarriered)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    collectAndSweep(vm);
    unsigned base = GCTestObject::liveCount();

    Ref holder = GCTestObject::create("holder"_s);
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

NEVER_INLINE static void createDetachedSubtree(Document& document, WeakPtr<Node, WeakPtrImplWithEventTargetData>& parentWeak, WeakPtr<Node, WeakPtrImplWithEventTargetData>& childWeak, RefPtr<Node>* childPin)
{
    Ref parent = HTMLDivElement::create(document);
    Ref child = HTMLDivElement::create(document);
    parent->appendChild(child);
    parentWeak = parent.get();
    childWeak = child.get();
    if (childPin)
        *childPin = child.copyRef();
}

// X1: tree links are traced edges, not references. A pinned child keeps its parent
// (m_parentNode is traced), and an unpinned detached subtree is collected.
TEST(GCDOM, NodesAreTracedNotPinned)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref document = createDocument();
    static_assert(IsGCAllocated<Node>);
    static_assert(GCMemberTraits<Element>::kind == GCMemberKind::GC);

    WeakPtr<Node, WeakPtrImplWithEventTargetData> parent;
    WeakPtr<Node, WeakPtrImplWithEventTargetData> child;
    RefPtr<Node> childPin;
    createDetachedSubtree(document, parent, child, &childPin);
    EXPECT_EQ(childPin->refCount(), 1u); // The tree holds no pin.
    clobberStack();
    collectAndSweep(vm);
    EXPECT_TRUE(child);
    EXPECT_TRUE(parent); // Kept by the child's traced parent link.
    childPin = nullptr;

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
        EXPECT_EQ(node.refCount(), 0u);
        weakPtrs.append(node);
        if (parent)
            parent->appendChild(node);
    }
}

// P4-H2: a node's create() returns T&, and the node is constructed unpinned: no pin and no pin-list entry. A Ref built
// from it pins it. A node that nothing stores is garbage at the next GC, a node in a tree is kept by the tree, and
// a node that the stack still references survives (the conservative scan).
TEST(GCDOM, NodesAreConstructedUnpinned)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    size_t youngPins = heap.youngPinCountForTesting();
    {
        GCKeepAliveRef node = HTMLDivElement::create(document);
        EXPECT_EQ(node->refCount(), 0u);
        EXPECT_EQ(heap.youngPinCountForTesting(), youngPins);
        {
            Ref pin = node.get();
            EXPECT_EQ(node->refCount(), 1u);
            EXPECT_EQ(heap.youngPinCountForTesting(), youngPins + 1);
        }
        EXPECT_EQ(node->refCount(), 0u);
    }

    Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>> garbage;
    Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>> inTree;
    Ref container = HTMLDivElement::create(document);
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
    collectAndSweep(vm);
    EXPECT_EQ(onStackWeak.get(), &onStack);
    EXPECT_EQ(onStack.refCount(), 0u);
}

// Event dispatch: an EventPath points to the nodes of its contexts without pins. A deep path moves its contexts to a
// heap buffer, which the conservative scan does not see, and registers with the node heap, whose "Dpin" constraint then
// calls its visit function (GCRootedStackObjectBase). This stand-in follows the same rules, with an inline capacity of 2.
class TestRootedNodePointers : private GCRootedStackObjectBase {
    WTF_FORBID_HEAP_ALLOCATION;
public:
    TestRootedNodePointers()
        : GCRootedStackObjectBase(&visit)
    {
    }

    ~TestRootedNodePointers()
    {
        unregisterIfRegistered();
    }

    void append(Node& node)
    {
        m_nodes.append(&node);
        registerIfOutOfLine(m_nodes.capacity() > inlineCapacity);
    }

private:
    static constexpr size_t inlineCapacity = 2;

    static void visit(const GCRootedStackObjectBase& base, JSC::AbstractSlotVisitor& visitor)
    {
        for (auto* node : static_cast<const TestRootedNodePointers&>(base).m_nodes)
            visitor.appendUnbarriered(gcCellForNode(*node));
    }

    Vector<Node*, inlineCapacity> m_nodes;
};

NEVER_INLINE static void appendUnpinnedNodes(Document& document, TestRootedNodePointers& pointers, Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>>& weakPtrs, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        auto& node = HTMLDivElement::create(document);
        weakPtrs.append(node);
        pointers.append(node);
    }
}

TEST(GCDOM, RootedStackObjectMarksItsOutOfLineBuffer)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref document = createDocument();
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    EXPECT_EQ(heap.rootedStackObjectCountForTesting(), 0u);

    Vector<WeakPtr<Node, WeakPtrImplWithEventTargetData>> weakPtrs;
    {
        TestRootedNodePointers pointers;
        appendUnpinnedNodes(document, pointers, weakPtrs, 100);
        EXPECT_EQ(heap.rootedStackObjectCountForTesting(), 1u);
        clobberStack();
        collectAndSweep(vm);
        // Nothing but the registered heap buffer points to the last 98 nodes.
        for (auto& weak : weakPtrs)
            EXPECT_TRUE(weak);
    }
    EXPECT_EQ(heap.rootedStackObjectCountForTesting(), 0u);

    clobberStack();
    collectAndSweep(vm);
    unsigned survivors = 0;
    for (auto& weak : weakPtrs)
        survivors += !!weak;
    // The stale copies of the first two nodes in the inline buffer stay in this frame.
    EXPECT_LE(survivors, conservativeSlack + 2);
}

// P4: Node::Node puts a node of a class with GCWeakPtrBases (an input: FormListedElement) on the weak list itself,
// knowing its class from the allocation's record of the cell, and leaves other nodes off it. The later rounds take the
// inline allocation path.
TEST(GCDOM, NodesOfWeakListedClassesAreListedAtConstruction)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref document = createDocument();
    for (unsigned i = 0; i < 3; ++i) {
        GCKeepAliveRef input = document->createElement(HTMLNames::inputTag, false);
        EXPECT_TRUE(input->hasGCFlag(GCObjectFlag::WeakListed));
        GCKeepAliveRef div = HTMLDivElement::create(document);
        EXPECT_FALSE(div->hasGCFlag(GCObjectFlag::WeakListed));
    }
}

// R1: GCMember<TreeScope> is a traced edge to the tree scope's root node, not a pin.
TEST(GCDOM, TreeScopeMemberIsTraced)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref document = createDocument();
    static_assert(GCMemberTraits<TreeScope>::kind == GCMemberKind::GC);

    Ref holder = GCTestObject::create();
    unsigned refCount = document->refCount();
    holder->setTreeScope(document.ptr());
    EXPECT_EQ(holder->treeScope(), static_cast<TreeScope*>(document.ptr()));
    // A traced edge, not a pin.
    EXPECT_EQ(document->refCount(), refCount);
    clobberStack();
    collectAndSweep(vm);
    EXPECT_EQ(holder->treeScope(), static_cast<TreeScope*>(document.ptr()));
    holder->setTreeScope(nullptr);
    EXPECT_EQ(document->refCount(), refCount);
}

NEVER_INLINE static void createAndReleaseTemporaries(unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        Ref temporary = GCTestObject::create();
        UNUSED_PARAM(temporary);
    }
}

NEVER_INLINE static void createWeaklyHeldPinnedObjects(Vector<Ref<GCTestObject>>& pins, Vector<WeakPtr<GCTestObject>>& weakPtrs, unsigned count, ASCIILiteral prefix)
{
    for (unsigned i = 0; i < count; ++i) {
        Ref object = GCTestObject::create(makeString(prefix, i));
        weakPtrs.append(object.get());
        pins.append(WTF::move(object));
    }
}

// List upkeep: entries whose pins were released after the collection that last pruned them are dropped, and the
// lists give back the capacity of their largest size.
TEST(GCDOM, ListUpkeepDropsReleasedPinsAndGivesBackCapacity)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    heap.runListUpkeep(GCDOMHeap::ListUpkeep::All);
    size_t pinListSizeBefore = heap.pinListSizeForTesting();
    size_t weakListSizeBefore = heap.weakListSizeForTesting();
    bool gcStress = JSC::Options::slowPathAllocsBetweenGCs();

    constexpr unsigned count = 40000;
    Vector<Ref<GCTestObject>> pins;
    Vector<WeakPtr<GCTestObject>> weakPtrs;
    createWeaklyHeldPinnedObjects(pins, weakPtrs, count, "upkeep"_s);
    // The entries become old with a nonzero count: an Eden collection no longer looks at them.
    collectAndSweep(vm);
    EXPECT_GE(heap.pinListSizeForTesting(), pinListSizeBefore + count);
    size_t pinListCapacity = heap.pinListCapacityForTesting();

    pins.clear();
    if (!gcStress) {
        // Released after the collection: the count-0 entries stay until something prunes the list.
        EXPECT_GE(heap.pinListSizeForTesting(), pinListSizeBefore + count);
        EXPECT_EQ(heap.pinListCapacityForTesting(), pinListCapacity);
    }
    heap.runListUpkeep(GCDOMHeap::ListUpkeep::IfWasteful);
    EXPECT_LE(heap.pinListSizeForTesting(), pinListSizeBefore);
    EXPECT_LT(heap.pinListCapacityForTesting(), static_cast<size_t>(count / 2));

    // The objects die; the collection prunes the weak list in place, and upkeep gives back its capacity.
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

// R2: the pin list's young part, Eden and full collections, and mutator-side compaction.
TEST(GCDOM, PinListYoungPartAndCompaction)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    EXPECT_EQ(heap.youngPinCountForTesting(), 0u);

    // Old pins: their entries predate the last GC end.
    Vector<Ref<GCTestObject>> oldPins;
    Vector<WeakPtr<GCTestObject>> oldWeakPtrs;
    createWeaklyHeldPinnedObjects(oldPins, oldWeakPtrs, 100, "old"_s);
    bool gcStress = JSC::Options::slowPathAllocsBetweenGCs(); // Collections run during the allocations.
    if (!gcStress)
        EXPECT_GE(heap.youngPinCountForTesting(), 100u);
    collectAndSweep(vm);
    EXPECT_EQ(heap.youngPinCountForTesting(), 0u);

    // Young pins survive an Eden collection, which walks only the young part.
    Vector<Ref<GCTestObject>> youngPins;
    Vector<WeakPtr<GCTestObject>> youngWeakPtrs;
    createWeaklyHeldPinnedObjects(youngPins, youngWeakPtrs, 100, "young"_s);
    Vector<WeakPtr<GCTestObject>> garbageWeakPtrs;
    createWeaklyHeldObjects(garbageWeakPtrs, 100);
    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
    EXPECT_EQ(heap.youngPinCountForTesting(), 0u);
    for (unsigned i = 0; i < 100; ++i) {
        ASSERT_TRUE(youngWeakPtrs[i]);
        EXPECT_EQ(youngWeakPtrs[i]->name(), makeString("young"_s, i));
        ASSERT_TRUE(oldWeakPtrs[i]);
        EXPECT_EQ(oldWeakPtrs[i]->name(), makeString("old"_s, i));
    }
    unsigned clearedGarbage = 0;
    for (auto& weakPtr : garbageWeakPtrs)
        clearedGarbage += !weakPtr;
    EXPECT_GE(clearedGarbage, 100 - conservativeSlack);

    // Re-pinning an old object whose entry was dropped appends a young entry, which the next Eden keeps.
    Ref repinned = oldPins[0].get();
    oldPins.removeAt(0);
    collectAndSweep(vm);
    repinned->deref();
    collectAndSweep(vm); // Drops the count-0 entry.
    repinned->ref();
    EXPECT_GE(heap.youngPinCountForTesting(), 1u);
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Eden);
    EXPECT_EQ(repinned->name(), "old0"_s);

    // Objects pinned once and released leave count-0 young entries; the mutator compacts the young part away when it
    // grows past the threshold (here 1000 instead of youngPinCountForCompaction), and leaves the old part alone. No
    // collection in between: it would make the entries old.
    heap.setYoungPinCountForCompactionForTesting(1000);
    {
        JSC::DeferGC deferGC(vm);
        size_t oldPinCount = heap.pinListSizeForTesting() - heap.youngPinCountForTesting();
        unsigned compactions = heap.pinListCompactionCountForTesting();
        createAndReleaseTemporaries(3000);
        EXPECT_LE(heap.youngPinCountForTesting(), 1001u);
        // At 1001 young entries, twice: each compaction leaves none (the young part started empty, at the Eden collection).
        EXPECT_GE(heap.pinListCompactionCountForTesting(), compactions + 2);
        EXPECT_EQ(heap.pinListSizeForTesting() - heap.youngPinCountForTesting(), oldPinCount);
    }
    heap.setYoungPinCountForCompactionForTesting(std::nullopt);

    clobberStack();
    collectAndSweep(vm);
    for (unsigned i = 1; i < 100; ++i) {
        ASSERT_TRUE(oldWeakPtrs[i]);
        EXPECT_EQ(oldWeakPtrs[i]->name(), makeString("old"_s, i));
        ASSERT_TRUE(youngWeakPtrs[i]);
        EXPECT_EQ(youngWeakPtrs[i]->name(), makeString("young"_s, i));
    }

    oldPins.clear();
    youngPins.clear();
    clobberStack();
    collectAndSweep(vm);
    unsigned cleared = 0;
    for (unsigned i = 1; i < 100; ++i)
        cleared += !oldWeakPtrs[i] + !youngWeakPtrs[i];
    EXPECT_GE(cleared, 198 - conservativeSlack);
}

// The mutator's compaction of the pin list's young part is amortized: while the young pins are live, it waits until the
// young part has doubled since the last compaction.
TEST(GCDOM, PinListCompactionIsAmortized)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    heap.setYoungPinCountForCompactionForTesting(1000);
    {
        JSC::DeferGC deferGC(vm);
        unsigned compactions = heap.pinListCompactionCountForTesting();
        Vector<Ref<GCTestObject>> pins;
        createPinnedObjects(pins, 4000);
        // At 1001 and 2003 young entries: each keeps them all, and the next waits for twice as many.
        EXPECT_LE(heap.pinListCompactionCountForTesting(), compactions + 3);
        EXPECT_GE(heap.youngPinCountForTesting(), 4000u);
        for (unsigned i = 0; i < pins.size(); ++i)
            EXPECT_EQ(pins[i]->name(), makeString("pinned"_s, i));
        pins.clear();
    }
    heap.setYoungPinCountForCompactionForTesting(std::nullopt);
    clobberStack();
    collectAndSweep(vm);
}

// R2: a CheckedPtr to a GC object is a pin, and mayBeObservedOutsideTree() reports pins and exposure.
TEST(GCDOM, CheckedPtrIsAPin)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref object = GCTestObject::create();
    EXPECT_EQ(object->checkedPtrCount(), 1u);
    {
        CheckedPtr checked = object.ptr();
        EXPECT_EQ(object->refCount(), 2u);
        EXPECT_EQ(object->checkedPtrCountWithoutThreadCheck(), 2u);
    }
    EXPECT_EQ(object->refCount(), 1u);

    EXPECT_TRUE(object->mayBeObservedOutsideTree());
    EXPECT_FALSE(object->isGCExposed());
    object->deref(); // No GC allocation until the ref() below.
    EXPECT_FALSE(object->mayBeObservedOutsideTree());
    object->ref();
}

NEVER_INLINE static void createObjectsWithTwoWeakFactories(Vector<WeakPtr<GCTestObject>>& primary, Vector<WeakPtr<GCTestWeakBase>>& secondary, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        Ref object = GCTestObjectWithListedWeakBase::create();
        if (i % 2)
            primary.append(static_cast<GCTestObject&>(object.get()));
        secondary.append(static_cast<GCTestWeakBase&>(object.get()));
    }
}

// R3: every WeakPtrFactory a GC object lists is cleared at the end of the GC that finds it dead, and a
// class with GCWeakPtrBases is on the weak list from construction.
TEST(GCDOM, WeakPointersOfEveryListedFactoryAreCleared)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);
    EXPECT_EQ(heap.youngWeakCountForTesting(), 0u);

    // Verify the factories as they are created (normally Debug only).
    SetForScope verify(g_shouldVerifyGCWeakPtrFactories, true);

    size_t weakListSize = heap.weakListSizeForTesting();
    {
        Ref object = GCTestObjectWithListedWeakBase::create();
        size_t sizeAfterCreation = heap.weakListSizeForTesting();
        if (!JSC::Options::slowPathAllocsBetweenGCs()) // A GC in the allocation prunes the list.
            EXPECT_EQ(sizeAfterCreation, weakListSize + 1); // No WeakPtr yet.
        WeakPtr<GCTestWeakBase> secondary = static_cast<GCTestWeakBase&>(object.get());
        WeakPtr<GCTestObject> primary = static_cast<GCTestObject&>(object.get());
        EXPECT_EQ(heap.weakListSizeForTesting(), sizeAfterCreation); // Listed once.
    }

    Vector<WeakPtr<GCTestObject>> primary;
    Vector<WeakPtr<GCTestWeakBase>> secondary;
    createObjectsWithTwoWeakFactories(primary, secondary, 50);
    clobberStack();
    // No sweep: the dead objects are intact, but both kinds of WeakPtrs must already read null.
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

NEVER_INLINE static void createWeaklyHeldObjectsAndKeepSome(Vector<Ref<GCTestObject>>& kept, Vector<WeakPtr<GCTestObject>>& weakPtrs, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        Ref object = GCTestObject::create(makeString("weak"_s, i));
        weakPtrs.append(object.get());
        if (!(i % 2))
            kept.append(WTF::move(object));
    }
}

// R3: the weak list's young part. An Eden collection clears the dead young entries' WeakPtrs and keeps
// the old entries, whose cells are marked.
TEST(GCDOM, WeakListYoungPart)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    Vector<Ref<GCTestObject>> oldObjects;
    Vector<WeakPtr<GCTestObject>> oldWeakPtrs;
    createWeaklyHeldObjectsAndKeepSome(oldObjects, oldWeakPtrs, 40);
    collectAndSweep(vm);
    EXPECT_EQ(heap.youngWeakCountForTesting(), 0u);

    Vector<Ref<GCTestObject>> youngObjects;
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

// P5-MARK-3: a full collection walks a weak list of 32768 entries or more in parallel chunks. Every dead entry's
// WeakPtrs are cleared, and every live entry stays listed (so its WeakPtrs are cleared when it dies later).
TEST(GCDOM, ParallelWeakListWalkKeepsLiveEntries)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& heap = gcDOMHeap(vm);
    collectAndSweep(vm);

    constexpr unsigned count = 100000;
    Vector<Ref<GCTestObject>> kept;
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

    // The survivors die: their entries must have survived the parallel compaction for their WeakPtrs to clear.
    kept.clear();
    clobberStack();
    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    unsigned clearedAfterRelease = 0;
    for (unsigned i = 0; i < count; i += 2)
        clearedAfterRelease += !weakPtrs[i];
    EXPECT_GE(clearedAfterRelease, count / 2 - conservativeSlack);
    collectAndSweep(vm);
}

// R3 (the verifier is Debug-only in normal runs): a WeakPtrFactory inside a GC object that its class does
// not list in GCWeakPtrBases would not be cleared at GC end. The verifier catches it when the factory is used.
TEST(GCDOMDeathTest, UnlistedWeakPtrBaseCrashes)
{
    ::testing::FLAGS_gtest_death_test_style = "threadsafe";
    ASSERT_DEATH_IF_SUPPORTED({
        auto& vm = mainThreadVM();
        JSC::JSLockHolder lock(vm);
        g_shouldVerifyGCWeakPtrFactories = true;
        Ref object = GCTestObjectWithUnlistedWeakBase::create();
        WeakPtr<GCTestWeakBase> weakPtr = static_cast<GCTestWeakBase&>(object.get());
    }, "GCTestObjectWithUnlistedWeakBase has a WeakPtrFactory at \\+[0-9]+ that is not in its GCWeakPtrBases");
}

NEVER_INLINE static void createUnexposedTargetsWithPendingActivity(unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        GCTestEventTarget::create()->setHasPendingActivityForTesting(true);
}

// R5: only exposed cells are on the pending-activity list (layout test fast/dom/gc-dom/pending-activity.html
// covers exposed ones): an unexposed object with pending activity is held only by pins, as a refcounted
// ActiveDOMObject without a wrapper is held only by refs today.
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
        Ref target = GCTestEventTarget::create();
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

// R6: a 16-aligned GC class gets a subspace without lower-tier precise cells (which are 8 mod 16), so
// every object is 16-aligned.
TEST(GCDOM, SixteenByteAlignedObjects)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    EXPECT_EQ(GCTestAlignedObject::s_gcTypeInfo.numberOfLowerTierPreciseCells, 0u);
    EXPECT_EQ(GCTestObject::s_gcTypeInfo.numberOfLowerTierPreciseCells, JSC::JSCell::numberOfLowerTierPreciseCells);

    Vector<Ref<GCTestAlignedObject>> objects;
    for (unsigned i = 0; i < 2 * JSC::JSCell::numberOfLowerTierPreciseCells + 10; ++i) {
        Ref object = GCTestAlignedObject::create();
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
        Ref object = GCTestObject::create();
        runAfterDeath(object.get(), deathCallback);
    }
}

// R4: a death callback runs after the GC that finds its object dead, from the run loop (or from an explicit
// drain after a synchronous collection), never from the GC or the sweep.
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
    Ref kept = GCTestObject::create("kept"_s);
    runAfterDeath(kept.get(), [&] {
        keptCallbackRan = true;
    });
    createObjectsWithDeathCallbacks(20);
    EXPECT_EQ(heap.deathCallbackCountForTesting(), callbacksBefore + 21);
    clobberStack();

    vm.heap.collectNow(JSC::Sync, JSC::CollectionScope::Full);
    vm.heap.assertIsAccessHolder();
    vm.heap.sweepSynchronously();
    drainDeferredGCWork(); // Not moved to the deferred-work queue yet: only the run loop task does that.
    EXPECT_EQ(s_deathCallbacksRun, 0u);
    Util::spinRunLoop(10);
    EXPECT_GE(s_deathCallbacksRun, 20 - conservativeSlack);
    EXPECT_EQ(s_deathCallbacksRunInGCDestructor, 0u);
    EXPECT_FALSE(keptCallbackRan);

    // A caller that drains right after a synchronous collection (GarbageCollectionController) moves them itself.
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

// R4: a node's death callbacks run after the GC that finds it dead, not when its last pin goes.
TEST(GCDOM, DeathCallbacksOfNodes)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref document = createDocument();
    // Static: the callbacks run after the GC that finds the node dead, which can be in a later test, after this
    // frame is gone (a captured local would then be a write into whatever frame took its place).
    static unsigned ran;
    ran = 0;
    RefPtr div = HTMLDivElement::create(document);
    runAfterDeath(*div, [] {
        ++ran;
    });
    runAfterDeath(*div, [] {
        ++ran;
    });
    EXPECT_EQ(ran, 0u);
    div = nullptr;
    EXPECT_EQ(ran, 0u); // Runs after the GC that finds the node dead.
}

// R7: with the WebThread (here: the testing switch), work that the GC destructor of a commonVM() cell defers
// on one of the two threads that act as the main thread is drained by the other.
TEST(GCDOM, MainVMDeferredWorkIsSharedBetweenThreads)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    drainDeferredGCWork();
    setMainVMDeferredGCWorkIsSharedForTesting(true);

    Ref object = GCTestObject::create();
    bool ran = false;
    // The other thread stands for the UI thread holding the web lock: this thread waits for it.
    Thread::create("GCDOM UI thread"_s, [&] {
        GCSweepScope scope(gcCell(object.get()));
        deferUntilAfterSweep([&] {
            ran = true;
        });
    })->waitForCompletion();
    EXPECT_FALSE(ran);
    drainDeferredGCWork();
    EXPECT_TRUE(ran);

    // The drain the other thread posted to commonVM()'s run loop finds nothing left.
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
        Ref mainObject = GCTestObject::create();
        RefPtr<GCTestObject> otherObject;
        {
            GCDOMVMScope scope(*otherVM);
            otherObject = GCTestObject::create();
        }

        // As GC destructors of each VM's cells would.
        {
            GCSweepScope scope(gcCell(mainObject.get()));
            deferUntilAfterSweep([&] { mainWorkRan = true; });
        }
        {
            GCSweepScope scope(gcCell(*otherObject));
            deferUntilAfterSweep([&] { otherWorkRan = true; });
        }
        EXPECT_FALSE(mainWorkRan);
        EXPECT_FALSE(otherWorkRan);

        // A paint worklet's teardown drains its own VM's work only.
        drainDeferredGCWork(*otherVM);
        EXPECT_TRUE(otherWorkRan);
        EXPECT_FALSE(mainWorkRan);

        drainDeferredGCWork();
        EXPECT_TRUE(mainWorkRan);

        otherObject = nullptr;
        otherVM = nullptr;
    }
}

// M1 recommendation 2: the run loop's drain of commonVM()'s deferred work is time-sliced. It runs the work in
// order, over several run loop tasks, and an explicit drain still runs everything.
TEST(GCDOM, RunLoopDrainOfDeferredWorkIsTimeSliced)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    drainDeferredGCWork();
    // Every check of the clock finds the slice used up: each task runs the minimum (8 items).
    setDeferredGCWorkTimeSliceForTesting(Seconds::fromNanoseconds(1));

    Ref object = GCTestObject::create();
    Vector<unsigned> ran;
    constexpr unsigned count = 100;
    auto deferWork = [&](unsigned base) {
        // As GC destructors of commonVM() cells would.
        GCSweepScope scope(gcCell(object.get()));
        for (unsigned i = 0; i < count; ++i)
            deferUntilAfterSweep([&ran, i, base] { ran.append(base + i); });
    };

    deferWork(0);
    EXPECT_TRUE(ran.isEmpty());
    unsigned slicesBefore = deferredGCWorkSliceCountForTesting();
    Util::spinRunLoop(1);
    EXPECT_LT(ran.size(), count);
    EXPECT_TRUE(Util::waitFor([&] { return ran.size() == count; }));
    EXPECT_GE(deferredGCWorkSliceCountForTesting() - slicesBefore, count / 8 - 1);
    for (unsigned i = 0; i < ran.size(); ++i)
        EXPECT_EQ(ran[i], i);

    // drainDeferredGCWork() (garbageCollectNow(), tests) is not sliced.
    deferWork(count);
    drainDeferredGCWork();
    EXPECT_EQ(ran.size(), 2 * count);
    for (unsigned i = 0; i < ran.size(); ++i)
        EXPECT_EQ(ran[i], i);

    setDeferredGCWorkTimeSliceForTesting(std::nullopt);
    Util::spinRunLoop(2); // The task posted for the second batch finds nothing left.
}

// M1 recommendation 1: allocateGCObject()'s inline main-thread path is off while anything that changes the
// VM, the Structure or the D11 checks is active on the main thread, and objects land in the right heap.
TEST(GCDOM, MainThreadAllocationFastPathReasons)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref object = GCTestObject::create();
    // While the sweep-time allocation check is on (Debug, --gc-stress), the main thread keeps one reason for good (P3XW).
    unsigned base = g_mainThreadGCAllocationSlowPathReasons;
    EXPECT_LE(base, 1u);
    Ref second = GCTestObject::create(); // The inline path, once the first allocation filled the slot.
    EXPECT_EQ(gcCell(second.get())->heap(), &vm.heap);
    {
        GCSweepScope scope(gcCell(object.get()));
        EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, base + 1);
    }
    EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, base);
    {
        // A scope for commonVM() (EventAllocationScope in a main-world global object) keeps the inline path.
        GCDOMVMScope scope(vm);
        EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, base);
    }

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        {
            GCDOMVMScope scope(*otherVM);
            EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, base + 1);
            Ref inOtherVM = GCTestObject::create();
            EXPECT_EQ(gcCell(inOtherVM.get())->heap(), &otherVM->heap);
            {
                GCDOMVMScope nested(vm);
                Ref inMainVM = GCTestObject::create();
                EXPECT_EQ(gcCell(inMainVM.get())->heap(), &vm.heap);
            }
        }
        EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, base);
        otherVM = nullptr;
    }
    Ref third = GCTestObject::create();
    EXPECT_EQ(gcCell(third.get())->heap(), &vm.heap);
}

// allocateGCObject()'s inline path is for the main thread only: its test (isMainThreadForGCAllocationFast(), on arm64
// the thread's TSD base register against the main thread's) is false on every other thread, which allocate in their
// own VMs through allocateGCObjectImpl() while the main thread allocates in commonVM().
TEST(GCDOM, InlineAllocationPathIsMainThreadOnly)
{
    auto& mainVM = mainThreadVM();
    JSC::JSLockHolder lock(mainVM);
    Ref warm = GCTestObject::create(); // Fills the inline path's slot.
    EXPECT_TRUE(isMainThreadForGCAllocationFast());
    EXPECT_EQ(gcCell(warm.get())->heap(), &mainVM.heap);
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
    // The register points into the thread's pthread_t, which is what makes it unique among live threads.
    auto pointsIntoPthread = [] {
        auto base = currentThreadTSDBaseForGCAllocation();
        auto self = std::bit_cast<uintptr_t>(pthread_self());
        return base >= self && base - self < 4096;
    };
    EXPECT_NE(g_mainThreadTSDBaseForGCAllocation, 0u);
    EXPECT_EQ(currentThreadTSDBaseForGCAllocation(), g_mainThreadTSDBaseForGCAllocation);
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
            // All the workers are alive at once from here on.
            ++started;
            while (started.load() < workerCount)
                Thread::yield();

            RefPtr vm = JSC::VM::create(JSC::HeapType::Small);
            {
                JSC::JSLockHolder lock(*vm);
                initializeWorkerDOMVMForTesting(*vm);
                setThreadDefaultDOMVM(vm.get());
                EXPECT_FALSE(isMainThreadForGCAllocationFast());
                Vector<Ref<GCTestObject>> objects;
                for (unsigned j = 0; j < 200; ++j) {
                    Ref object = GCTestObject::create();
                    EXPECT_EQ(gcCell(object.get())->heap(), &vm->heap);
                    objects.append(WTF::move(object));
                }
                // Release the pins before the VM goes away, as WorkerOrWorkletThread does.
                objects.clear();
                vm = nullptr; // The last ref is the lock holder's.
            }
            setThreadDefaultDOMVM(nullptr);
        }));
    }
    // A thread without a DOM VM.
    threads.append(Thread::create("GCDOM thread without a VM"_s, [] {
        EXPECT_FALSE(isMainThreadForGCAllocationFast());
    }));

    // The main thread keeps taking the inline path meanwhile.
    Vector<Ref<GCTestObject>> mainObjects;
    for (unsigned i = 0; i < 1000; ++i) {
        Ref object = GCTestObject::create();
        EXPECT_EQ(gcCell(object.get())->heap(), &mainVM.heap);
        mainObjects.append(WTF::move(object));
    }
    EXPECT_TRUE(isMainThreadForGCAllocationFast());
    for (auto& thread : threads)
        thread->waitForCompletion();

#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
    // Threads alive at the same time, the main thread included, have distinct TSD bases.
    for (unsigned i = 0; i < workerCount; ++i) {
        EXPECT_NE(workerTSDBases[i], 0u);
        EXPECT_NE(workerTSDBases[i], g_mainThreadTSDBaseForGCAllocation);
        for (unsigned j = i + 1; j < workerCount; ++j)
            EXPECT_NE(workerTSDBases[i], workerTSDBases[j]);
    }
#endif
    EXPECT_TRUE(isMainThreadForGCAllocationFast());
    Ref last = GCTestObject::create();
    EXPECT_EQ(gcCell(last.get())->heap(), &mainVM.heap);
}

// P4: for a class whose constructCell is the generated default, allocateGCObject()'s inline path writes the cell's
// header itself (GCTypeInfo::mainVMInertHeaderWord): the inert Structure's ID and type info blob, cell state
// DefinitelyWhite, and a null butterfly, as JSFoo::constructCell() does.
TEST(GCDOM, InlineAllocationPathWritesTheConstructCellHeader)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    auto& info = GCTestObject::s_gcTypeInfo;
    Ref first = GCTestObject::create(); // Fills the inline path's slot.
    EXPECT_TRUE(info.hasTrivialConstructCell);
    EXPECT_NE(info.mainVMInertHeaderWord, 0u);
    EXPECT_NE(info.mainVMFreeList, nullptr);

    bool gcStress = JSC::Options::slowPathAllocsBetweenGCs(); // Collections run during the allocations.
    Vector<Ref<GCTestObject>> objects;
    for (unsigned i = 0; i < 100; ++i) {
        Ref object = GCTestObject::create(makeString("header"_s, i));
        // No collection has visited it yet.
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
    // A collection visits the cells and keeps them; their headers are still the inert ones.
    clobberStack();
    collectAndSweep(vm);
    check();
    for (unsigned i = 0; i < objects.size(); ++i)
        EXPECT_EQ(objects[i]->name(), makeString("header"_s, i));
}

// H5: the GC-destructor scope of commonVM() cells is main-thread globals (g_mainVMGCDestructorScope); other VMs'
// cells use the per-thread scope. Both count for isInGCDestructor() on the thread that entered them, and only there.
TEST(GCDOM, GCDestructorScopeOfMainAndOtherVMCells)
{
    auto& vm = mainThreadVM();
    JSC::JSLockHolder lock(vm);
    Ref object = GCTestObject::create();
    EXPECT_TRUE(isMainVMGCCell(gcCell(object.get())));
    EXPECT_FALSE(isInGCDestructor());
    unsigned baseReasons = g_mainThreadGCAllocationSlowPathReasons;

    RefPtr otherVM = JSC::VM::create(JSC::HeapType::Small);
    {
        JSC::JSLockHolder otherLock(*otherVM);
        initializeWorkerDOMVMForTesting(*otherVM);
        RefPtr<GCTestObject> otherObject;
        {
            GCDOMVMScope scope(*otherVM);
            otherObject = GCTestObject::create();
        }
        EXPECT_FALSE(isMainVMGCCell(gcCell(*otherObject)));
        {
            GCSweepScope mainScope(gcCell(object.get()));
            EXPECT_EQ(g_mainVMGCDestructorScope.depth, 1u);
            EXPECT_EQ(g_mainVMGCDestructorScope.types[0], &GCTestObject::s_gcTypeInfo);
            EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, baseReasons + 1);
            EXPECT_TRUE(isInGCDestructor());
            bool otherThreadIsInGCDestructor = true;
            Thread::create("GCDOM not sweeping"_s, [&] {
                otherThreadIsInGCDestructor = isInGCDestructor();
            })->waitForCompletion();
            EXPECT_FALSE(otherThreadIsInGCDestructor);
            {
                GCSweepScope otherScope(gcCell(*otherObject));
                EXPECT_EQ(g_mainVMGCDestructorScope.depth, 1u);
                EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, baseReasons + 1);
                EXPECT_TRUE(isInGCDestructor());
            }
            EXPECT_TRUE(isInGCDestructor());
        }
        EXPECT_FALSE(isInGCDestructor());
        EXPECT_EQ(g_mainVMGCDestructorScope.depth, 0u);
        EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, baseReasons);
        {
            GCSweepScope otherScope(gcCell(*otherObject));
            EXPECT_TRUE(isInGCDestructor());
            EXPECT_EQ(g_mainVMGCDestructorScope.depth, 0u);
            EXPECT_EQ(g_mainThreadGCAllocationSlowPathReasons, baseReasons);
        }
        EXPECT_FALSE(isInGCDestructor());
        otherObject = nullptr;
        otherVM = nullptr;
    }
}

// MARK: - Allocation microbenchmark (M1 recommendation 1)

// Not run by default. Run with
//   TestWebKitAPI --gtest_also_run_disabled_tests --gtest_filter=GCDOMBenchmark.*
// It prints the median and minimum time per object, over rounds of `count` allocations each, for
// natively created events and GC test objects. Each round includes the collections and sweeps that the
// allocations cause, as real allocation sites see them.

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
// The dead stack where CFRunLoopRunSpecific() pushes __CFRunLoopRun()'s frame is cleared on kCFRunLoopEntry
// (CommonVM.cpp). CF only writes the received message into that frame's 3 KB mach message buffer, so without the
// clearing, pointers that run loop observer work (GC, rendering updates) left there at the previous run's
// kCFRunLoopExit are conservative roots for the whole next run.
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

// One run of the current run loop in the default mode, which calls `callback` from a timer, then stops.
NEVER_INLINE static void runCurrentRunLoopOnce(void (*callback)())
{
    CFRunLoopTimerContext context { 0, reinterpret_cast<void*>(callback), nullptr, nullptr, nullptr };
    auto timer = adoptCF(CFRunLoopTimerCreate(nullptr, CFAbsoluteTimeGetCurrent(), 0, 0, 0, [](CFRunLoopTimerRef, void* info) {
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

    // A kCFRunLoopExit observer leaves pointers to the objects in the dead stack below it, where the next run's
    // __CFRunLoopRun() frame goes.
    auto exitObserver = adoptCF(CFRunLoopObserverCreate(nullptr, kCFRunLoopExit, false, 0, [](CFRunLoopObserverRef, CFRunLoopActivity, void*) {
        leaveStackResidue();
    }, nullptr));
    CFRunLoopAddObserver(CFRunLoopGetCurrent(), exitObserver.get(), kCFRunLoopDefaultMode);
    runCurrentRunLoopOnce([] { });
    CFRunLoopObserverInvalidate(exitObserver.get());

    EXPECT_EQ(stackResidueObjectsAliveAtExit, 16u);

    // A collection from a timer of the next run, with that frame live: the objects die (but for conservative slack).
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

template<typename Function>
static void runAllocationBenchmark(ASCIILiteral name, unsigned count, unsigned rounds, const Function& allocate)
{
    allocate(count); // Warm up: subspaces, blocks, the Structure.
    Vector<double> nanosecondsPerObject;
    for (unsigned round = 0; round < rounds; ++round) {
        auto start = MonotonicTime::now();
        allocate(count);
        nanosecondsPerObject.append((MonotonicTime::now() - start).nanoseconds() / count);
    }
    std::ranges::sort(nanosecondsPerObject);
    printf("GCDOMBenchmark %s: median %.2f ns, min %.2f ns per object (%u rounds of %u)\n", name.characters(), nanosecondsPerObject[rounds / 2], nanosecondsPerObject[0], rounds, count);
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
