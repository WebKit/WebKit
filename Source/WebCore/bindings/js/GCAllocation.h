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
class Heap;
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

struct GCTypeInfo {
    ASCIILiteral name;
    unsigned objectSize;
    unsigned cellSize;
    const JSC::ClassInfo* jsClassInfo;
    JSC::Structure* (*createInertStructure)(JSC::VM&);
    JSC::Structure* (*exposedStructure)(JSC::VM&, JSDOMGlobalObject&);
    void (*constructJSCell)(JSC::JSCell*, JSC::VM&, JSC::Structure*);
    JSC::JSObject* (*createOutOfLineWrapper)(JSC::Structure*, JSDOMGlobalObject&, void* object);
    void (*visitSlot)(void* object, JSC::SlotVisitor&);
    void (*visitAbstract)(void* object, JSC::AbstractSlotVisitor&);
    bool (*isReachableFromOpaqueRoots)(void* object, JSC::AbstractSlotVisitor&);
    void (*clearAllWeakPointers)(void* object);
    bool (*reconcileWeakMembers)(void* object, JSC::Heap&);
    bool (*ownsWeakPtrFactory)(const void* object, const void* factory);
    bool weakListedAtConstruction;
    bool hasTrivialConstructCell;
    bool (*hasPendingActivity)(const void* object);
    uint8_t numberOfLowerTierPreciseCells;
    EventTarget* (*asEventTarget)(void* object);
    void (*destroy)(JSC::JSCell*);
    const GCObject& (*asGCObject)(const void* object);

    WEBCORE_EXPORT const JSC::IsoHeapCellType& heapCellType() const;

    mutable std::atomic<JSC::IsoHeapCellType*> lazyHeapCellType { nullptr };
    mutable std::atomic<unsigned> index { 0 };

    mutable JSC::FreeList* mainVMFreeList { nullptr };
    mutable JSC::Structure* mainVMInertStructure { nullptr };
    mutable uint64_t mainVMInertHeaderWord { 0 };

    WEBCORE_EXPORT static const GCTypeInfo& forCell(const JSC::JSCell*);
    WEBCORE_EXPORT static const GCTypeInfo* tryForCell(const JSC::JSCell*);

    template<typename Visitor> void visit(void* object, Visitor& visitor) const
    {
        if constexpr (std::is_same_v<Visitor, JSC::SlotVisitor>)
            visitSlot(object, visitor);
        else
            visitAbstract(object, visitor);
    }
};

ALWAYS_INLINE void* cellBody(const JSC::JSCell* cell)
{
    return std::bit_cast<void*>(std::bit_cast<uintptr_t>(cell) + 16);
}

#define WEBCORE_MAKE_GC_ALLOCATED(Class) \
public: \
    using GCSelfType = Class; \
    static constexpr bool allowCompactPointers = false; \
    WEBCORE_EXPORT static const WebCore::GCTypeInfo s_gcTypeInfo; \
    ALWAYS_INLINE void* operator new(size_t size) \
    { \
        RELEASE_ASSERT(size == sizeof(GCSelfType));  \
        return WebCore::allocateGCObject(size, s_gcTypeInfo); \
    } \
    void* operator new(size_t, void*) = delete; \
    [[noreturn]] void operator delete(void*) { RELEASE_ASSERT_NOT_REACHED(); }  \
    template<typename> friend void WebCore::destroyGCObject(JSC::JSCell*);  \
private:

#define WEBCORE_MAKE_GC_ALLOCATED_IMPL(Class) WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(Class, Class)
#define WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(Class, IDLClass) \
    constinit const WebCore::GCTypeInfo Class::s_gcTypeInfo = WebCore::makeGCTypeInfo<Class, typename WebCore::JSDOMWrapperConverterTraits<IDLClass>::WrapperClass>(#Class ""_s)

struct MainVMGCDestructorScope {
    static constexpr unsigned maxTrackedDepth = 16;
    unsigned depth;
    std::array<const GCTypeInfo*, maxTrackedDepth> types;
#if ASSERT_ENABLED
    std::array<const JSC::JSCell*, maxTrackedDepth> cells;
#endif
};
WEBCORE_EXPORT extern MainVMGCDestructorScope mainVMGCDestructorScope;

WEBCORE_EXPORT extern unsigned mainThreadGCAllocationSlowPathReasons;

WEBCORE_EXPORT void enterGCDestructorOfOtherVMCell(JSC::JSCell*);
WEBCORE_EXPORT void exitGCDestructorOfOtherVMCell();

ALWAYS_INLINE bool isMainVMGCCell(const JSC::JSCell* cell)
{
    auto* heapCell = const_cast<JSC::JSCell*>(cell);
    auto* vm = JSC::PreciseAllocation::isPreciseAllocation(heapCell) ? &JSC::PreciseAllocation::fromCell(cell)->vm() : &JSC::MarkedBlock::blockFor(cell)->vm();
    return vm == g_commonVMOrNull;
}

class GCSweepScope {
    WTF_MAKE_NONCOPYABLE(GCSweepScope);
public:
    ALWAYS_INLINE GCSweepScope(JSC::JSCell* cell, const GCTypeInfo& info)
        : m_isMainVMCell(isMainVMGCCell(cell))
    {
        if (m_isMainVMCell) [[likely]] {
            auto& scope = mainVMGCDestructorScope;
            if (scope.depth < MainVMGCDestructorScope::maxTrackedDepth) {
                scope.types[scope.depth] = &info;
#if ASSERT_ENABLED
                scope.cells[scope.depth] = cell;
#endif
            }
            ++scope.depth;
            ++mainThreadGCAllocationSlowPathReasons;
        } else
            enterGCDestructorOfOtherVMCell(cell);
    }
    explicit GCSweepScope(JSC::JSCell* cell)
        : GCSweepScope(cell, GCTypeInfo::forCell(cell))
    {
    }
    ALWAYS_INLINE ~GCSweepScope()
    {
        if (m_isMainVMCell) [[likely]] {
            ASSERT(mainVMGCDestructorScope.depth);
            ASSERT(mainThreadGCAllocationSlowPathReasons);
            --mainVMGCDestructorScope.depth;
            --mainThreadGCAllocationSlowPathReasons;
        } else
            exitGCDestructorOfOtherVMCell();
    }
private:
    bool m_isMainVMCell;
};

#if ASAN_ENABLED
ALWAYS_INLINE void unpoisonGCObjectMemory(void* body, size_t cellSize) { ASAN_UNPOISON_MEMORY_REGION(body, cellSize - 16); }
ALWAYS_INLINE void poisonGCObjectMemory(void* body, size_t cellSize) { ASAN_POISON_MEMORY_REGION(body, cellSize - 16); }
#else
ALWAYS_INLINE void unpoisonGCObjectMemory(void*, size_t) { }
#endif

template<typename Class> void destroyGCObject(JSC::JSCell* cell)
{
    auto* object = std::bit_cast<Class*>(std::bit_cast<uintptr_t>(cell) + 16);
    GCSweepScope scope(cell, Class::s_gcTypeInfo);
    if constexpr (requires { object->willBeDestroyedByGC(); })
        object->willBeDestroyedByGC();
    if constexpr (requires { object->setDidBeginCheckedPtrDeletion(); })
        object->setDidBeginCheckedPtrDeletion();
    object->Class::~Class();
#if ASAN_ENABLED
    poisonGCObjectMemory(object, roundUpToMultipleOf<16>(16 + sizeof(Class)));
#endif
}

template<typename JSClass> concept HasTrivialGCConstructCell = std::is_same_v<typename JSClass::GCTrivialConstructCellClass, JSClass>;

WEBCORE_EXPORT JSC::Structure* getGCDOMStructure(JSDOMGlobalObject&, const JSC::ClassInfo*, JSC::Structure* (*createStructure)(JSC::VM&, JSC::JSGlobalObject*, JSC::JSValue), JSC::JSObject* (*createPrototype)(JSC::VM&, JSDOMGlobalObject&));

template<typename Class, typename JSClass> constexpr GCTypeInfo makeGCTypeInfo(ASCIILiteral name)
{
    static_assert(std::is_same_v<typename Class::GCSelfType, Class>, "A GC-allocated subclass must use WEBCORE_MAKE_GC_ALLOCATED(Class) in its header.");
    static_assert(!::AllowCompactPointers<Class*>::value, "GC-allocated classes must not specialize AllowCompactPointers");
    static_assert(!::allowCompactPointers<Class*>(), "GC-allocated classes must not allow compact or packed pointers");
    static_assert(alignof(Class) <= 16, "MarkedBlock atoms are 16-aligned, so the object at cell + 16 is at most 16-aligned.");
    static_assert(16 + sizeof(Class) <= JSC::MarkedSpace::largeCutoff, "IsoSubspace cell size must not exceed MarkedSpace::largeCutoff.");
    static_assert(std::is_base_of_v<typename Class::GCRootType, Class>);
    static_assert(std::is_base_of_v<GCObject, typename Class::GCRootType>);
    static_assert(std::is_base_of_v<JSDOMGCWrapper<typename JSClass::GCWrapperRoot>, JSClass>);
    static_assert(std::is_base_of_v<typename JSClass::GCWrapperRoot, Class>);
    static_assert(std::is_base_of_v<typename Class::GCRootType, typename JSClass::GCWrapperRoot>);
    if constexpr (HasTrivialGCConstructCell<JSClass>)
        static_assert(sizeof(JSClass) == JSClass::inlineObjectOffset && JSClass::inlineObjectOffset == 16);

    bool (*isReachableFromOpaqueRoots)(void*, JSC::AbstractSlotVisitor&) = nullptr;
    if constexpr (requires (void* object, JSC::AbstractSlotVisitor& visitor) { { Class::gcIsReachableFromOpaqueRoots(object, visitor) } -> std::same_as<bool>; })
        isReachableFromOpaqueRoots = &Class::gcIsReachableFromOpaqueRoots;
    else if constexpr (requires (void* object, JSC::AbstractSlotVisitor& visitor) { { JSClass::isReachableFromOpaqueRoots(object, visitor) } -> std::same_as<bool>; })
        isReachableFromOpaqueRoots = &JSClass::isReachableFromOpaqueRoots;

    using WeakPtrBases = typename GCWeakPtrDetail::Concat<typename GCWeakPtrDetail::PrimaryWeakPtrBase<Class>::type, typename GCWeakPtrDetail::OtherWeakPtrBases<Class>::type>::type;
    using WeakPtrOperations = GCWeakPtrDetail::Operations<Class, WeakPtrBases>;
    constexpr bool hasOtherWeakPtrBases = GCWeakPtrDetail::Operations<Class, typename GCWeakPtrDetail::OtherWeakPtrBases<Class>::type>::count;
    if constexpr (requires { typename Class::GCPrimaryWeakPtrBase; } && !hasOtherWeakPtrBases) {
        static_assert(requires (const typename Class::GCPrimaryWeakPtrBase::WeakValueType& object) { object.weakPtrFactoryDidCreateImpl(); },
            "The primary weak base's WTF hook must reach GCObject::weakPtrFactoryDidCreateImpl()");
    }
    void (*clearAllWeakPointers)(void*) = nullptr;
    bool (*ownsWeakPtrFactory)(const void*, const void*) = nullptr;
    constexpr bool hasOwnedObjectsWithWeakPointers = requires (const Class& object)
    {
        object.gcClearWeakPointersOfOwnedObjects();
    };
    if constexpr (WeakPtrOperations::count && hasOwnedObjectsWithWeakPointers) {
        clearAllWeakPointers = [](void* object) {
            auto& typedObject = *static_cast<const Class*>(object);
            WeakPtrOperations::clearAll(typedObject);
            typedObject.gcClearWeakPointersOfOwnedObjects();
        };
        ownsWeakPtrFactory = [](const void* object, const void* factory) {
            return WeakPtrOperations::owns(*static_cast<const Class*>(object), factory);
        };
    } else if constexpr (hasOwnedObjectsWithWeakPointers) {
        static_assert(!requires (const Class& object) {
            Class::gcClearWeakPointers(object);
        }, "Not supported together");
        clearAllWeakPointers = [](void* object) {
            static_cast<const Class*>(object)->gcClearWeakPointersOfOwnedObjects();
        };
    } else if constexpr (WeakPtrOperations::count) {
        clearAllWeakPointers = [](void* object) {
            WeakPtrOperations::clearAll(*static_cast<const Class*>(object));
        };
        ownsWeakPtrFactory = [](const void* object, const void* factory) {
            return WeakPtrOperations::owns(*static_cast<const Class*>(object), factory);
        };
    } else if constexpr (requires (const Class& object) { Class::gcClearWeakPointers(object); }) {
        clearAllWeakPointers = [](void* object) {
            Class::gcClearWeakPointers(*static_cast<const Class*>(object));
        };
    }

    bool (*hasPendingActivity)(const void*) = nullptr;
    if constexpr (requires (const void* object) { { JSClass::hasPendingActivity(object) } -> std::same_as<bool>; }) {
        hasPendingActivity = &JSClass::hasPendingActivity;
    } else if constexpr (requires (const Class& object) { { object.hasPendingActivity() } -> std::same_as<bool>; }) {
        hasPendingActivity = [](const void* object) {
            return static_cast<const Class*>(object)->hasPendingActivity();
        };
    }

    bool (*reconcileWeakMembers)(void*, JSC::Heap&) = nullptr;
    if constexpr (requires (Class& object, JSC::Heap& heap) { { object.reconcileGCWeakMembers(heap) } -> std::same_as<bool>; }) {
        reconcileWeakMembers = [](void* object, JSC::Heap& heap) {
            return static_cast<Class*>(object)->reconcileGCWeakMembers(heap);
        };
    }

    EventTarget* (*asEventTarget)(void*) = nullptr;
    if constexpr (std::is_base_of_v<EventTarget, Class>) {
        asEventTarget = [](void* object) -> EventTarget* {
            return static_cast<Class*>(object);
        };
    }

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
        .reconcileWeakMembers = reconcileWeakMembers,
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

WEBCORE_EXPORT void* allocateGCObjectImpl(const GCTypeInfo&);

WEBCORE_EXPORT extern unsigned mainThreadGCAllocationSlowPathReasons;

ALWAYS_INLINE bool isMainThreadForGCAllocation()
{
#if OS(DARWIN) && !USE(WEB_THREAD)
    return pthread_main_np();
#else
    return isMainThread();
#endif
}

WEBCORE_EXPORT extern Thread* mainThreadForGCAllocation;

#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
ALWAYS_INLINE uintptr_t currentThreadTSDBaseForGCAllocation()
{
    uintptr_t result;
    __asm__("mrs %x[result], TPIDRRO_EL0" : [result] "=r" (result));
    return result & ~static_cast<uintptr_t>(7);
}

WEBCORE_EXPORT extern uintptr_t mainThreadTSDBaseForGCAllocation;
#endif

ALWAYS_INLINE bool isMainThreadForGCAllocationFast()
{
#if OS(DARWIN) && !USE(WEB_THREAD) && CPU(ARM64)
    bool result = currentThreadTSDBaseForGCAllocation() == mainThreadTSDBaseForGCAllocation;
    ASSERT(result == (mainThreadForGCAllocation && pthread_main_np()));
    return result;
#elif OS(DARWIN) && !USE(WEB_THREAD)
    auto* mainThread = mainThreadForGCAllocation;
    return mainThread && Thread::currentMayBeNull() == mainThread;
#else
    return isMainThreadForGCAllocation();
#endif
}

WEBCORE_EXPORT extern JSC::JSCell* lastMainVMGCAllocationCell;
WEBCORE_EXPORT extern const GCTypeInfo* lastMainVMGCAllocationType;

ALWAYS_INLINE void GCObject::didConstructUnpinnedGCRoot(const void* rootThis) const
{
    setRootOffset(rootThis);
    auto* cell = std::bit_cast<JSC::JSCell*>(std::bit_cast<uintptr_t>(rootThis) - 16);
    if (isMainThreadForGCAllocationFast() && cell == lastMainVMGCAllocationCell) [[likely]] {
        ASSERT(&GCTypeInfo::forCell(cell) == lastMainVMGCAllocationType);
        if (lastMainVMGCAllocationType->weakListedAtConstruction) [[unlikely]]
            appendToWeakListAtConstruction(cell);
    } else
        didConstructUnpinnedGCRootSlow(cell);
}

WEBCORE_EXPORT extern const bool* mainVMMutatorShouldBeFenced;

ALWAYS_INLINE void constructInertMainVMCell(JSC::JSCell* cell, uint64_t headerWord)
{
    std::array<uint64_t, 2> header { headerWord, 0 };
    memcpySpan(unsafeMakeSpan(std::bit_cast<uint8_t*>(cell), sizeof(header)), asByteSpan(header));
#if CPU(X86) || CPU(X86_64)
    WTF::compilerFence();
#else
    if (*mainVMMutatorShouldBeFenced) [[unlikely]]
        WTF::storeStoreFence();
#endif
}

ALWAYS_INLINE void* allocateGCObject(size_t size, const GCTypeInfo& info)
{
    ASSERT(size == info.objectSize);
#if !ENABLE(GC_VALIDATION)
    if (isMainThreadForGCAllocationFast() && !mainThreadGCAllocationSlowPathReasons) [[likely]] {
        if (auto* freeList = info.mainVMFreeList) [[likely]] {
            auto noCell = [] -> JSC::HeapCell* {
                return nullptr;
            };
            size_t cellSize = roundUpToMultipleOf<16>(16 + size);
            if (auto* cell = static_cast<JSC::JSCell*>(freeList->allocateWithCellSize(noCell, cellSize))) [[likely]] {
                lastMainVMGCAllocationCell = cell;
                lastMainVMGCAllocationType = &info;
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

WEBCORE_EXPORT JSC::VM& currentThreadDOMVM();
WEBCORE_EXPORT JSC::VM* currentThreadDOMVMIfExists();
WEBCORE_EXPORT void setThreadDefaultDOMVM(JSC::VM*);

class GCDOMVMScope {
    WTF_MAKE_NONCOPYABLE(GCDOMVMScope);
public:
    WEBCORE_EXPORT explicit GCDOMVMScope(JSC::VM&);
    WEBCORE_EXPORT ~GCDOMVMScope();
private:
    JSC::VM* m_previous;
    bool m_disablesMainThreadFastPath;
};

class GCExposureScope {
    WTF_MAKE_NONCOPYABLE(GCExposureScope);
public:
    WEBCORE_EXPORT GCExposureScope(JSC::VM&, JSC::Structure&);
    WEBCORE_EXPORT ~GCExposureScope();
    bool wasConsumed() const { return m_consumed; }

    JSC::VM& vm() const { return m_vm; }
    JSC::Structure* consumeFor(const GCTypeInfo&);

private:
    JSC::VM& m_vm;
    JSC::Structure& m_structure;
    GCExposureScope* m_previous;
    bool m_consumed { false };
    bool m_disablesMainThreadFastPath;
};

WEBCORE_EXPORT void deferUntilAfterSweep(Function<void()>&&);
WEBCORE_EXPORT void deferDeref(void*, void (*deref)(void*));
WEBCORE_EXPORT bool isInGCDestructor();
WEBCORE_EXPORT bool isAtSweepTime();
#if ASSERT_ENABLED
WEBCORE_EXPORT bool isGCCellBeingDestroyedForDebugging(const JSC::JSCell*);
#endif
WEBCORE_EXPORT void drainDeferredGCWork();
WEBCORE_EXPORT void drainDeferredGCWork(JSC::VM&);
void drainDeferredGCWorkFromRunLoop();
WEBCORE_EXPORT void setDeferredGCWorkTimeSliceForTesting(std::optional<Seconds>);
WEBCORE_EXPORT unsigned deferredGCWorkSliceCountForTesting();
void enqueueDeferredGCWork(JSC::VM&, Function<void()>&&);
void didDestroyVMForDeferredGCWork(JSC::VM&);
WEBCORE_EXPORT void setMainVMDeferredGCWorkIsSharedForTesting(bool);

} // namespace WebCore
