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

#pragma once

#include <JavaScriptCore/FreeListInlines.h>
#include <JavaScriptCore/JSCell.h>
#include <JavaScriptCore/MarkedSpace.h>
#include <WebCore/CommonVM.h>
#include <WebCore/GCObject.h>
#include <array>
#include <atomic>
#include <concepts>
#include <wtf/Function.h>
#include <wtf/MainThread.h>
#include <wtf/MathExtras.h>
#include <wtf/Seconds.h>
#include <wtf/StdLibExtras.h>
#include <wtf/Threading.h>
#include <wtf/text/ASCIILiteral.h>

#if ASAN_ENABLED
#include <sanitizer/asan_interface.h>
#endif

#if OS(DARWIN) && !USE(WEB_THREAD)
#include <pthread.h>
#endif

namespace JSC {
class AbstractSlotVisitor;
class IsoHeapCellType;
class JSCell;
class JSGlobalObject;
class JSObject;
class JSValue;
class SlotVisitor;
class Structure;
class VM;
struct ClassInfo;
}

namespace WebCore {

class EventTarget;
class JSDOMGlobalObject;
template<typename> class JSDOMGCWrapper;
template<typename> struct JSDOMWrapperConverterTraits;

// Per C++ GC class. Constant-initialized (no global constructor); see makeGCTypeInfo().
struct GCTypeInfo {
    ASCIILiteral name;
    unsigned objectSize; // sizeof(Class)
    unsigned cellSize; // roundUpToMultipleOf<16>(16 + sizeof(Class))
    const JSC::ClassInfo* jsClassInfo; // JS class used for this C++ class (D2)
    JSC::Structure* (*createInertStructure)(JSC::VM&); // JSFoo::createInertStructure
    JSC::Structure* (*exposedStructure)(JSC::VM&, JSDOMGlobalObject&); // getDOMStructure<JSFoo>
    void (*constructJSCell)(JSC::JSCell*, JSC::VM&, JSC::Structure*); // JSFoo::constructCell (§3.2 step 5)
    JSC::JSObject* (*createOutOfLineWrapper)(JSC::Structure*, JSDOMGlobalObject&, void* object); // JSFoo::createOutOfLine (isolated worlds; caches itself)
    void (*visitSlot)(void* object, JSC::SlotVisitor&); // Class::visitGCMembers, non-virtual
    void (*visitAbstract)(void* object, JSC::AbstractSlotVisitor&);
    bool (*isReachableFromOpaqueRoots)(void* object, JSC::AbstractSlotVisitor&); // nullptr unless GenerateIsReachable
    void (*clearAllWeakPointers)(void* object); // every WeakPtrFactory in Class (GCObject.h); thread-agnostic. nullptr if none
    bool (*ownsWeakPtrFactory)(const void* object, const void* factory); // the verifier; nullptr if Class names no weak base
    bool weakListedAtConstruction; // Class has GCWeakPtrBases: on the weak list from didConstructGCRoot()
    // JSClass's constructCell is the generated default (HasTrivialGCConstructCell): allocateGCObject()'s inline path
    // writes the header itself (mainVMInertHeaderWord).
    bool hasTrivialConstructCell;
    bool (*hasPendingActivity)(const void* object); // ActiveDOMObject::hasPendingActivity(); nullptr unless Class has it (§2.6)
    // The subspace's lower-tier precise cells sit at 8 mod 16, so the object at cell + 16 is only 8-aligned
    // there. A 16-aligned class (Document, script elements: the 128-bit UUID in their identifiers) has none,
    // and all of its cells are MarkedBlock atoms, which are 16-aligned (phase3-spec §3.2, N2).
    uint8_t numberOfLowerTierPreciseCells;
    EventTarget* (*asEventTarget)(void* object); // nullptr unless Class is an EventTarget (GC EventTargets: Node, A1)
    void (*destroy)(JSC::JSCell*); // destroyGCObject<Class>
    const GCObject& (*asGCObject)(const void* object); // derived-to-base; B addition (the GCObject subobject offset is per class)

    // The subspace's IsoHeapCellType: NeedsDestruction, destroy, clientData = this. Created
    // on first use and never destroyed (an IsoHeapCellType cannot be constant-initialized).
    WEBCORE_EXPORT const JSC::IsoHeapCellType& heapCellType() const;

    mutable std::atomic<JSC::IsoHeapCellType*> lazyHeapCellType { nullptr };
    mutable std::atomic<unsigned> index { 0 }; // 1-based, assigned on first use process-wide

    // commonVM()'s free list and inert Structure for this class: allocateGCObject()'s inline path. Set by
    // the first allocation in commonVM(), which never goes away. Used on the main thread only (on iOS, the
    // thread that holds the web lock).
    mutable JSC::FreeList* mainVMFreeList { nullptr };
    mutable JSC::Structure* mainVMInertStructure { nullptr };
    // The header word of mainVMInertStructure (StructureID | type info blob << 32) when hasTrivialConstructCell, else 0.
    // Set with mainVMFreeList, before it.
    mutable uint64_t mainVMInertHeaderWord { 0 };

    // subspace -> IsoHeapCellType::clientData. The cell must be an inline GC cell.
    WEBCORE_EXPORT static const GCTypeInfo& forCell(const JSC::JSCell*);
    // nullptr if the cell is not an inline GC cell.
    WEBCORE_EXPORT static const GCTypeInfo* tryForCell(const JSC::JSCell*);

    template<typename Visitor> void visit(void* object, Visitor& visitor) const
    {
        if constexpr (std::is_same_v<Visitor, JSC::SlotVisitor>)
            visitSlot(object, visitor);
        else
            visitAbstract(object, visitor);
    }
};

// The C++ object embedded in an inline GC cell.
ALWAYS_INLINE void* cellBody(const JSC::JSCell* cell)
{
    return std::bit_cast<void*>(std::bit_cast<uintptr_t>(cell) + 16);
}

// Header macro (replaces WTF_MAKE_TZONE_ALLOCATED(Class)).
#define WEBCORE_MAKE_GC_ALLOCATED(Class) \
public: \
    using GCSelfType = Class; \
    WEBCORE_EXPORT static const WebCore::GCTypeInfo s_gcTypeInfo; \
    ALWAYS_INLINE void* operator new(size_t size) { RELEASE_ASSERT(size == sizeof(GCSelfType)); /* a subclass without its own macro; a constant at each new-expression */ return WebCore::allocateGCObject(size, s_gcTypeInfo); } \
    void* operator new(size_t, void*) = delete; \
    [[noreturn]] void operator delete(void*) { RELEASE_ASSERT_NOT_REACHED(); } /* needed by new-expressions; never called */ \
    template<typename> friend void WebCore::destroyGCObject(JSC::JSCell*); /* the destructor may be private */ \
private:

// Root classes add, once:  using GCRootType = Event;   (Event.h)

// .cpp macros (replace WTF_MAKE_TZONE_ALLOCATED_IMPL(Class)). Need "JSClass.h" included.
#define WEBCORE_MAKE_GC_ALLOCATED_IMPL(Class) WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(Class, Class)
#define WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(Class, IDLClass) \
    constinit const WebCore::GCTypeInfo Class::s_gcTypeInfo = WebCore::makeGCTypeInfo<Class, typename WebCore::JSDOMWrapperConverterTraits<IDLClass>::WrapperClass>(#Class ""_s)

// Runs at sweep on the mutator. The static type is exact (D2), so the destructor is called
// non-virtually.

// The GC-destructor scope (D11, P3XW): isInGCDestructor(), the D11 subspace check in allocateGCObjectImpl(), and
// the VM that deferred work goes to. commonVM()'s cells are swept on the main thread (on iOS, the web lock
// holder) and are nearly every destroyed cell, so their scope is plain globals: entering and leaving it is a few
// loads and stores inlined into destroyGCObject(). A thread_local would cost a _tlv_get_addr call per access
// (WebCore is a dylib), several per destroyed cell (H5; M2 tuning measured the per-cell scope at 0.7% of the
// TodoMVC-jQuery process). Cells of other VMs (workers, paint worklets) use the out-of-line per-thread scope.
struct MainVMGCDestructorScope {
    static constexpr unsigned maxTrackedDepth = 16;
    unsigned depth;
    std::array<const GCTypeInfo*, maxTrackedDepth> types; // of the cells being destroyed, outermost first
#if ASSERT_ENABLED
    std::array<const JSC::JSCell*, maxTrackedDepth> cells;
#endif
};
WEBCORE_EXPORT extern MainVMGCDestructorScope g_mainVMGCDestructorScope; // main thread only (on iOS, the web lock holder)

WEBCORE_EXPORT extern unsigned g_mainThreadGCAllocationSlowPathReasons; // see allocateGCObject()

WEBCORE_EXPORT void enterGCDestructorOfOtherVMCell(JSC::JSCell*);
WEBCORE_EXPORT void exitGCDestructorOfOtherVMCell();

ALWAYS_INLINE bool isMainVMGCCell(const JSC::JSCell* cell)
{
    // HeapCell::vm(), without JSCellInlines.h.
    auto* heapCell = const_cast<JSC::JSCell*>(cell);
    auto* vm = JSC::PreciseAllocation::isPreciseAllocation(heapCell) ? &JSC::PreciseAllocation::fromCell(cell)->vm() : &JSC::MarkedBlock::blockFor(cell)->vm();
    return vm == g_commonVMOrNull;
}

// Marks "in GC destructor" for the D11 checks (isInGCDestructor(); allocateGCObjectImpl() refuses to
// allocate in the subspace of a cell whose destructor is running).
class GCSweepScope {
    WTF_MAKE_NONCOPYABLE(GCSweepScope);
public:
    ALWAYS_INLINE GCSweepScope(JSC::JSCell* cell, const GCTypeInfo& info)
        : m_isMainVMCell(isMainVMGCCell(cell))
    {
        if (m_isMainVMCell) [[likely]] {
            auto& scope = g_mainVMGCDestructorScope;
            if (scope.depth < MainVMGCDestructorScope::maxTrackedDepth) {
                scope.types[scope.depth] = &info;
#if ASSERT_ENABLED
                scope.cells[scope.depth] = cell;
#endif
            }
            ++scope.depth;
            // allocateGCObject() takes allocateGCObjectImpl(), which checks the scope.
            ++g_mainThreadGCAllocationSlowPathReasons;
        } else
            enterGCDestructorOfOtherVMCell(cell);
    }
    explicit GCSweepScope(JSC::JSCell* cell) // tests
        : GCSweepScope(cell, GCTypeInfo::forCell(cell))
    {
    }
    ALWAYS_INLINE ~GCSweepScope()
    {
        if (m_isMainVMCell) [[likely]] {
            ASSERT(g_mainVMGCDestructorScope.depth);
            ASSERT(g_mainThreadGCAllocationSlowPathReasons);
            --g_mainVMGCDestructorScope.depth;
            --g_mainThreadGCAllocationSlowPathReasons;
        } else
            exitGCDestructorOfOtherVMCell();
    }
private:
    bool m_isMainVMCell;
};

#if ASSERT_ENABLED
WEBCORE_EXPORT void assertGCObjectIsDestroyable(JSC::JSCell*, unsigned pinCount);
#endif

// ASan (INTERFACE-CHANGES P4-XA). JSC recycles cells through its own free lists, so ASan cannot see a use of a
// GC DOM object after its sweep. With ASan the object's memory (cell + 16 to the end of the cell) is poisoned
// right after its destructor and unpoisoned when the cell is allocated again: a later access through a stale
// pointer, a pin or a registry is a use-after-poison report. The cell's first 16 bytes (the JS header: JSC's
// zap word and free-list link) stay accessible, so the sweeper and the allocator never touch poisoned memory.
// A pinned object destroyed outside VM shutdown is reported on stderr (the Debug assertion above): its pin
// will be released into poisoned memory.
#if ASAN_ENABLED
WEBCORE_EXPORT void reportGCObjectDestroyedWhilePinned(JSC::JSCell*, ASCIILiteral className, unsigned pinCount);
ALWAYS_INLINE void unpoisonGCObjectMemory(void* body, size_t cellSize) { ASAN_UNPOISON_MEMORY_REGION(body, cellSize - 16); }
ALWAYS_INLINE void poisonGCObjectMemory(void* body, size_t cellSize) { ASAN_POISON_MEMORY_REGION(body, cellSize - 16); }
#else
ALWAYS_INLINE void unpoisonGCObjectMemory(void*, size_t) { }
#endif

// A class may define `void willBeDestroyedByGC()` (non-virtual, found by name on the exact class): it runs
// right before the destructor, with the whole object intact, for teardown that needs members of the
// most-derived class (SVGElement::detachAllProperties(), INTERFACE-CHANGES P3C-9). It is a GC destructor
// too: it may only touch memory the object owns (phase3-spec §7.1).
template<typename Class> void destroyGCObject(JSC::JSCell* cell)
{
    auto* object = std::bit_cast<Class*>(std::bit_cast<uintptr_t>(cell) + 16);
    GCSweepScope scope(cell, Class::s_gcTypeInfo);
#if ASSERT_ENABLED
    assertGCObjectIsDestroyable(cell, object->GCObject::refCount());
#elif ASAN_ENABLED
    if (unsigned pinCount = object->GCObject::refCount()) [[unlikely]]
        reportGCObjectDestroyedWhilePinned(cell, Class::s_gcTypeInfo.name, pinCount);
#endif
    if constexpr (requires { object->willBeDestroyedByGC(); })
        object->willBeDestroyedByGC();
    // A base with its own CanMakeCheckedPtr (HTMLMediaElement's PlatformMediaSessionClient) asserts that its
    // deletion went through the checked-pointer delete; the GC destroys instead.
    if constexpr (requires { object->setDidBeginCheckedPtrDeletion(); })
        object->setDidBeginCheckedPtrDeletion();
    object->Class::~Class();
#if ASAN_ENABLED
    poisonGCObjectMemory(object, roundUpToMultipleOf<16>(16 + sizeof(Class)));
#endif
}

// The generator names the JS class itself in GCTrivialConstructCellClass when its constructCell is the default
// (CodeGeneratorJS.pm): placement new through the JSDOMGCWrapper constructor chain, which stores only the header and a
// null butterfly, then JSCell::finishCreation(), which only fences. A subclass that inherits the alias names its base,
// so it does not qualify.
template<typename JSClass> concept HasTrivialGCConstructCell = std::is_same_v<typename JSClass::GCTrivialConstructCellClass, JSClass>;

// Shared by makeGCTypeInfo: getDOMStructure<JSClass>() without needing JSDOMWrapperCache.h here.
WEBCORE_EXPORT JSC::Structure* getGCDOMStructure(JSDOMGlobalObject&, const JSC::ClassInfo*, JSC::Structure* (*createStructure)(JSC::VM&, JSC::JSGlobalObject*, JSC::JSValue), JSC::JSObject* (*createPrototype)(JSC::VM&, JSDOMGlobalObject&));

template<typename Class, typename JSClass> constexpr GCTypeInfo makeGCTypeInfo(ASCIILiteral name)
{
    static_assert(std::is_same_v<typename Class::GCSelfType, Class>, "A GC-allocated subclass must use WEBCORE_MAKE_GC_ALLOCATED(Class) in its header.");
    static_assert(alignof(Class) <= 16, "MarkedBlock atoms are 16-aligned, so the object at cell + 16 is at most 16-aligned.");
    static_assert(16 + sizeof(Class) <= JSC::MarkedSpace::largeCutoff, "IsoSubspace cell size must not exceed MarkedSpace::largeCutoff.");
    static_assert(std::is_base_of_v<typename Class::GCRootType, Class>);
    static_assert(std::is_base_of_v<GCObject, typename Class::GCRootType>);
    // The JS root class may wrap a subclass of the C++ GC root (JSHTMLCollection wraps HTMLCollection,
    // whose C++ GC root is NodeList). The root is at offset 0 of every subclass, so cell + 16 is a
    // valid pointer to either.
    static_assert(std::is_base_of_v<JSDOMGCWrapper<typename JSClass::GCWrapperRoot>, JSClass>);
    static_assert(std::is_base_of_v<typename JSClass::GCWrapperRoot, Class>);
    static_assert(std::is_base_of_v<typename Class::GCRootType, typename JSClass::GCWrapperRoot>);
    // The header and the butterfly (GCTypeInfo::mainVMInertHeaderWord, constructInertMainVMCell()) are the whole JS part
    // of the cell.
    if constexpr (HasTrivialGCConstructCell<JSClass>)
        static_assert(sizeof(JSClass) == JSClass::inlineObjectOffset && JSClass::inlineObjectOffset == 16);

    // A C++ class may decide for itself (INTERFACE-CHANGES P5-L1S): its static gcIsReachableFromOpaqueRoots(void* object,
    // AbstractSlotVisitor&) makes its exposed cells conditional roots even when its JS class has no
    // [GenerateIsReachable], so that only some classes of one JS class (the rule-owned CSS declarations) are.
    bool (*isReachableFromOpaqueRoots)(void*, JSC::AbstractSlotVisitor&) = nullptr;
    if constexpr (requires (void* object, JSC::AbstractSlotVisitor& visitor) { { Class::gcIsReachableFromOpaqueRoots(object, visitor) } -> std::same_as<bool>; })
        isReachableFromOpaqueRoots = &Class::gcIsReachableFromOpaqueRoots;
    else if constexpr (requires (void* object, JSC::AbstractSlotVisitor& visitor) { { JSClass::isReachableFromOpaqueRoots(object, visitor) } -> std::same_as<bool>; })
        isReachableFromOpaqueRoots = &JSClass::isReachableFromOpaqueRoots;

    // Weak pointer factories (GCObject.h): the primary base's and GCWeakPtrBases.
    using WeakPtrBases = typename GCWeakPtrDetail::Concat<typename GCWeakPtrDetail::PrimaryWeakPtrBase<Class>::type, typename GCWeakPtrDetail::OtherWeakPtrBases<Class>::type>::type;
    using WeakPtrOperations = GCWeakPtrDetail::Operations<Class, WeakPtrBases>;
    constexpr bool hasOtherWeakPtrBases = GCWeakPtrDetail::Operations<Class, typename GCWeakPtrDetail::OtherWeakPtrBases<Class>::type>::count;
    if constexpr (requires { typename Class::GCPrimaryWeakPtrBase; } && !hasOtherWeakPtrBases) {
        // Otherwise nothing would put the cell on the weak list. A class that also inherits another hook
        // (ContextDestructionObserver's) must say which one it means: `using GCObject::weakPtrFactoryDidCreateImpl;`.
        static_assert(requires (const typename Class::GCPrimaryWeakPtrBase::WeakValueType& object) { object.weakPtrFactoryDidCreateImpl(); },
            "The primary weak base's WTF hook must reach GCObject::weakPtrFactoryDidCreateImpl()");
    }
    void (*clearAllWeakPointers)(void*) = nullptr;
    bool (*ownsWeakPtrFactory)(const void*, const void*) = nullptr;
    // Weak pointers into the memory the object owns die with it (GCObject.h, INTERFACE-CHANGES P4-XC).
    constexpr bool hasOwnedObjectsWithWeakPointers = requires (const Class& object) { object.gcClearWeakPointersOfOwnedObjects(); };
    if constexpr (WeakPtrOperations::count && hasOwnedObjectsWithWeakPointers) {
        clearAllWeakPointers = [](void* object) {
            auto& typedObject = *static_cast<const Class*>(object);
            WeakPtrOperations::clearAll(typedObject);
            typedObject.gcClearWeakPointersOfOwnedObjects();
        };
        ownsWeakPtrFactory = [](const void* object, const void* factory) { return WeakPtrOperations::owns(*static_cast<const Class*>(object), factory); };
    } else if constexpr (hasOwnedObjectsWithWeakPointers) {
        static_assert(!requires (const Class& object) { Class::gcClearWeakPointers(object); }, "Not supported together");
        clearAllWeakPointers = [](void* object) { static_cast<const Class*>(object)->gcClearWeakPointersOfOwnedObjects(); };
    } else if constexpr (WeakPtrOperations::count) {
        clearAllWeakPointers = [](void* object) { WeakPtrOperations::clearAll(*static_cast<const Class*>(object)); };
        ownsWeakPtrFactory = [](const void* object, const void* factory) { return WeakPtrOperations::owns(*static_cast<const Class*>(object), factory); };
    } else if constexpr (requires (const Class& object) { Class::gcClearWeakPointers(object); }) {
        // Before GCPrimaryWeakPtrBase. The verifier cannot check such a class.
        clearAllWeakPointers = [](void* object) { Class::gcClearWeakPointers(*static_cast<const Class*>(object)); };
    }

    // An exposed cell whose object reports pending activity is a root ("Dact", GCDOMHeap.h). The GC calls
    // it with the world stopped, on a GC thread, as generated wrapper owners call it today. The generated
    // JS class of an [ActiveDOMObject] interface has a static hasPendingActivity(const void*) (generator
    // G2, INTERFACE-CHANGES P3G-2), inherited by its JS subclasses; a C++ class without one may have its own.
    bool (*hasPendingActivity)(const void*) = nullptr;
    if constexpr (requires (const void* object) { { JSClass::hasPendingActivity(object) } -> std::same_as<bool>; })
        hasPendingActivity = &JSClass::hasPendingActivity;
    else if constexpr (requires (const Class& object) { { object.hasPendingActivity() } -> std::same_as<bool>; })
        hasPendingActivity = [](const void* object) { return static_cast<const Class*>(object)->hasPendingActivity(); };

    // GC EventTargets (INTERFACE-CHANGES P3G-1): jsEventTargetCast/JSEventTarget::toWrapped find them through this.
    EventTarget* (*asEventTarget)(void*) = nullptr;
    if constexpr (std::is_base_of_v<EventTarget, Class>)
        asEventTarget = [](void* object) -> EventTarget* { return static_cast<Class*>(object); };

    return GCTypeInfo {
        .name = name,
        .objectSize = sizeof(Class),
        .cellSize = static_cast<unsigned>(roundUpToMultipleOf<16>(16 + sizeof(Class))),
        .jsClassInfo = JSClass::info(),
        .createInertStructure = &JSClass::createInertStructure,
        .exposedStructure = [](JSC::VM&, JSDOMGlobalObject& globalObject) -> JSC::Structure* {
            return getGCDOMStructure(globalObject, JSClass::info(), &JSClass::createStructure, &JSClass::createPrototype);
        },
        .constructJSCell = &JSClass::constructCell,
        .createOutOfLineWrapper = [](JSC::Structure* structure, JSDOMGlobalObject& globalObject, void* object) -> JSC::JSObject* {
            return JSClass::createOutOfLine(structure, globalObject, *static_cast<Class*>(object));
        },
        .visitSlot = [](void* object, JSC::SlotVisitor& visitor) { static_cast<const Class*>(object)->visitGCMembers(visitor); },
        .visitAbstract = [](void* object, JSC::AbstractSlotVisitor& visitor) { static_cast<const Class*>(object)->visitGCMembers(visitor); },
        .isReachableFromOpaqueRoots = isReachableFromOpaqueRoots,
        .clearAllWeakPointers = clearAllWeakPointers,
        .ownsWeakPtrFactory = ownsWeakPtrFactory,
        .weakListedAtConstruction = hasOtherWeakPtrBases || hasOwnedObjectsWithWeakPointers,
        .hasTrivialConstructCell = HasTrivialGCConstructCell<JSClass>,
        .hasPendingActivity = hasPendingActivity,
        .numberOfLowerTierPreciseCells = alignof(Class) > 8 ? static_cast<uint8_t>(0) : JSC::JSCell::numberOfLowerTierPreciseCells,
        .asEventTarget = asEventTarget,
        .destroy = &destroyGCObject<Class>,
        .asGCObject = [](const void* object) -> const GCObject& { return *static_cast<const Class*>(object); },
    };
}

// Allocation. Inline fast path; slow path in GCAllocation.cpp.
WEBCORE_EXPORT void* allocateGCObjectImpl(const GCTypeInfo&); // returns cell + 16, body zeroed, header valid

// Nonzero while the main thread's allocations cannot take allocateGCObject()'s inline path: inside a
// GCExposureScope, a GCDOMVMScope or default DOM VM other than commonVM(), or the GC destructor of a
// commonVM() cell (allocateGCObjectImpl() checks those). Main thread only (on iOS, the web lock holder).
WEBCORE_EXPORT extern unsigned g_mainThreadGCAllocationSlowPathReasons;

ALWAYS_INLINE bool isMainThreadForGCAllocation()
{
#if OS(DARWIN) && !USE(WEB_THREAD)
    return pthread_main_np(); // == WTF::isMainThread(), without the call into WTF.
#else
    return isMainThread();
#endif
}

// The main thread's WTF::Thread, set when commonVM() is created (CommonVM.cpp). The inline allocation path tests for the
// main thread without a call through a stub to pthread_main_np(). On arm64 it compares the thread's TSD base register
// with the main thread's (g_mainThreadTSDBaseForGCAllocation). Elsewhere it compares Thread::currentMayBeNull() with
// this; that is a TLS load with HAVE(FAST_TLS), and without <pthread/tsd_private.h> a pthread_getspecific() call.
// Node::Node does not test.
WEBCORE_EXPORT extern Thread* g_mainThreadForGCAllocation;

#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
// The current thread's TSD base, read inline as libpthread and SecureARM64EHashPins::keyForCurrentThread() read it:
// TPIDRRO_EL0, without the CPU number that some OS versions keep in its low 3 bits. It points into the thread's
// pthread_t, so no two live threads share it.
ALWAYS_INLINE uintptr_t currentThreadTSDBaseForGCAllocation()
{
    uintptr_t result;
    __asm__("mrs %x[result], TPIDRRO_EL0" : [result] "=r" (result));
    return result & ~static_cast<uintptr_t>(7);
}

// The main thread's TSD base, set with g_mainThreadForGCAllocation (CommonVM.cpp); 0, no thread's, until then.
WEBCORE_EXPORT extern uintptr_t g_mainThreadTSDBaseForGCAllocation;
#endif

ALWAYS_INLINE bool isMainThreadForGCAllocationFast()
{
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
    // A register read and a compare, with no call through a stub. The main thread never exits, so no other thread
    // has its TSD base.
    bool result = currentThreadTSDBaseForGCAllocation() == g_mainThreadTSDBaseForGCAllocation;
    ASSERT(result == (g_mainThreadForGCAllocation && pthread_main_np()));
    return result;
#elif OS(DARWIN) && !USE(WEB_THREAD)
    // Null until commonVM() exists; Thread::currentMayBeNull() is null only on a thread WTF never saw, which is
    // not the main thread once commonVM() exists.
    auto* mainThread = g_mainThreadForGCAllocation;
    return mainThread && Thread::currentMayBeNull() == mainThread;
#else
    return isMainThreadForGCAllocation();
#endif
}

// The last cell allocated in commonVM() for a GC DOM object, by either allocation path, and its type. Written only by
// the thread that allocates in commonVM() (the main thread; on iOS, the web lock holder). Node::Node reads it to learn
// its own type without a subspace lookup; a nested allocation in between replaces it, and the constructor then takes
// the lookup.
WEBCORE_EXPORT extern JSC::JSCell* g_lastMainVMGCAllocationCell;
WEBCORE_EXPORT extern const GCTypeInfo* g_lastMainVMGCAllocationType;

// commonVM()'s Heap::addressOfMutatorShouldBeFenced(); set when commonVM() is created (CommonVM.cpp).
WEBCORE_EXPORT extern const bool* g_mainVMMutatorShouldBeFenced;

// JSFoo::constructCell(cell, commonVM(), info.mainVMInertStructure) for a class with a trivial constructCell:
// JSCell(VM&, Structure*) stores the StructureID and the Structure's type info blob (cell state DefinitelyWhite),
// JSObjectWithButterfly a null butterfly, and JSCell::finishCreation() is commonVM()'s Heap::mutatorFence().
ALWAYS_INLINE void constructInertMainVMCell(JSC::JSCell* cell, uint64_t headerWord)
{
    std::array<uint64_t, 2> header { headerWord, 0 };
    memcpySpan(unsafeMakeSpan(std::bit_cast<uint8_t*>(cell), sizeof(header)), asByteSpan(header));
#if CPU(X86) || CPU(X86_64)
    WTF::compilerFence();
#else
    if (*g_mainVMMutatorShouldBeFenced) [[unlikely]]
        WTF::storeStoreFence();
#endif
}

ALWAYS_INLINE void* allocateGCObject(size_t size, const GCTypeInfo& info)
{
    // operator new checked that size is sizeof(Class) (WEBCORE_MAKE_GC_ALLOCATED), so this is not a load in Release.
    ASSERT(size == info.objectSize);
#if !ENABLE(GC_VALIDATION)
    // Main thread, commonVM(), nothing that changes the VM or the Structure: pop the subspace's free list
    // here, as JSC::LocalAllocator::allocate() does, and leave everything else (refilling the free list,
    // which may collect and sweep) to allocateGCObjectImpl(). No safepoint between the pop and the header.
    if (isMainThreadForGCAllocationFast() && !g_mainThreadGCAllocationSlowPathReasons) [[likely]] {
        if (auto* freeList = info.mainVMFreeList) [[likely]] {
            auto noCell = []() -> JSC::HeapCell* { return nullptr; };
            size_t cellSize = roundUpToMultipleOf<16>(16 + size);
            if (auto* cell = static_cast<JSC::JSCell*>(freeList->allocateWithCellSize(noCell, cellSize))) [[likely]] {
                g_lastMainVMGCAllocationCell = cell;
                g_lastMainVMGCAllocationType = &info;
                if (uint64_t headerWord = info.mainVMInertHeaderWord) [[likely]]
                    constructInertMainVMCell(cell, headerWord);
                else
                    info.constructJSCell(cell, *commonVMOrNull(), info.mainVMInertStructure);
                void* body = cellBody(cell);
                unpoisonGCObjectMemory(body, cellSize);
                zeroSpan(unsafeMakeSpan(static_cast<uint8_t*>(body), cellSize - 16));
                return body;
            }
        }
    }
#endif
    return allocateGCObjectImpl(info);
}

// VM selection (D9).
WEBCORE_EXPORT JSC::VM& currentThreadDOMVM(); // exposure scope VM > GCDOMVMScope > thread default > RELEASE_ASSERT
WEBCORE_EXPORT JSC::VM* currentThreadDOMVMIfExists();
WEBCORE_EXPORT void setThreadDefaultDOMVM(JSC::VM*); // worker/worklet controllers; main thread lazily = commonVM()

class GCDOMVMScope { // paint worklets
    WTF_MAKE_NONCOPYABLE(GCDOMVMScope);
public:
    WEBCORE_EXPORT explicit GCDOMVMScope(JSC::VM&);
    WEBCORE_EXPORT ~GCDOMVMScope();
private:
    JSC::VM* m_previous;
    bool m_disablesMainThreadFastPath;
};

// Born-exposed allocation (D4). Consumed by the first allocation whose
// info.jsClassInfo == structure.classInfoForCells() while the scope is active.
class GCExposureScope {
    WTF_MAKE_NONCOPYABLE(GCExposureScope);
public:
    WEBCORE_EXPORT GCExposureScope(JSC::VM&, JSC::Structure&);
    WEBCORE_EXPORT ~GCExposureScope();
    bool wasConsumed() const { return m_consumed; }

    JSC::VM& vm() const { return m_vm; }
    // Returns the Structure and marks the scope consumed if it applies to `info`.
    JSC::Structure* consumeFor(const GCTypeInfo&);

private:
    JSC::VM& m_vm;
    JSC::Structure& m_structure;
    GCExposureScope* m_previous;
    bool m_consumed { false };
    bool m_disablesMainThreadFastPath;
};

// Deferred work (D11). One queue per VM (the VM whose cell's destructor deferred it), kept by the
// VM's thread; drained only from the run loop: by a zero-delay task posted on first enqueue (on
// the sweeping VM's run loop), and at the end of each worker run loop iteration. Not on allocation
// exit or at GC end: the work runs destructors (a document's last deref), which an allocation site
// cannot expect. Outside sweep time, deferUntilAfterSweep() runs the work right away: no sweep is in
// progress, and a thread without a DOM VM could not drain it.
// P3XW: sweep-time code (isAtSweepTime()) must not allocate GC objects (Events!), directly or through
// what it releases: JSC's allocator slow path RELEASE_ASSERTs there. Teardown that may allocate (a Page,
// frame or document detach, render tree or animation teardown, event queueing) goes through
// deferUntilAfterSweep(). allocateGCObjectImpl() checks this deterministically in Debug, under
// --gc-stress and with WEBKIT_GC_DOM_CHECK_SWEEP_ALLOCATION=1.
WEBCORE_EXPORT void deferUntilAfterSweep(Function<void()>&&);
WEBCORE_EXPORT void deferDeref(void* object, void (*deref)(void*)); // used by GCMember dtors during sweep
WEBCORE_EXPORT bool isInGCDestructor(); // true inside destroyGCObject
// isInGCDestructor(), or this thread's DOM VM's heap is not Running (a sweep run by an allocation, the
// incremental sweeper or the collection epilogue: JS wrapper destructors, weak finalizers; GC callbacks).
WEBCORE_EXPORT bool isAtSweepTime();
#if ASSERT_ENABLED
WEBCORE_EXPORT bool isGCCellBeingDestroyedForDebugging(const JSC::JSCell*);
#endif
// Drains every queue of this thread (run loop entry points). No-op inside a GC destructor; skips a
// queue that is already being drained further up the stack.
WEBCORE_EXPORT void drainDeferredGCWork();
// Drains only `vm`'s queue: callers that act on one VM (a collection of that VM, its teardown).
WEBCORE_EXPORT void drainDeferredGCWork(JSC::VM&);
// The run loop tasks' drain: as drainDeferredGCWork(), but commonVM()'s queue stops after a time slice
// and posts a task for the rest (GCAllocation.cpp).
void drainDeferredGCWorkFromRunLoop();
// Testing: the time slice (nullopt: the default or WEBKIT_GC_DOM_DEFERRED_WORK_SLICE_MS; 0: no slicing),
// and how many drains ran out of time.
WEBCORE_EXPORT void setDeferredGCWorkTimeSliceForTesting(std::optional<Seconds>);
WEBCORE_EXPORT unsigned deferredGCWorkSliceCountForTesting();
// Queues work for `vm`'s thread and schedules the drain on its run loop, even outside a GC destructor
// (runAfterDeath callbacks). That thread only.
void enqueueDeferredGCWork(JSC::VM&, Function<void()>&&);
// ~JSVMClientData, after draining: forgets `vm`'s queue.
void didDestroyVMForDeferredGCWork(JSC::VM&);
// iOS WebKitLegacy: commonVM()'s deferred work is one queue shared by the UI thread and the WebThread (R7).
// Testing: the same on any platform.
WEBCORE_EXPORT void setMainVMDeferredGCWorkIsSharedForTesting(bool);

} // namespace WebCore
