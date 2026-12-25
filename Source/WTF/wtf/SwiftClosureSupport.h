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

#include <optional>
#include <type_traits>
#include <wtf/Compiler.h>
#include <wtf/SwiftBridging.h>

// The parts of CompletionHandler and Function that WTF's Swift protocols name. They are kept apart so that WTF's Swift
// does not import the rest of WTF along with them.

namespace WTF {

// The C ABI a Swift closure reduces to, used by the `CxxCompletionHandler` Swift protocol to build a
// CompletionHandler out of a Swift closure.
using SwiftClosureInvoke = void (* WTF_NONNULL)(void* WTF_NONNULL context, void* WTF_NULLABLE argument);
using SwiftClosureDestroy = void (* WTF_NONNULL)(void* WTF_NONNULL context);

// The same for the `CxxFunction` Swift protocol. `arguments` has the address of each argument, and `result` is where
// the result goes, or null if the function returns void.
using SwiftFunctionInvoke = void (* WTF_NONNULL)(void* WTF_NONNULL context, void* WTF_NONNULL const* WTF_NONNULL arguments, void* WTF_NULLABLE result);

// Lets Function.h take a non-null pointer without -Wnullability-completeness flagging its other pointers.
using SwiftClosureContext = void* WTF_NONNULL;

#ifdef __swift__
// How a CompletionHandler passes its argument to a Swift closure, mirroring passArgumentToSwift(). The
// `CxxCompletionHandler` Swift protocol uses these to pick the initializer that matches.
struct SwiftNoArgument { };
struct SwiftCopiedArgument { };
struct SwiftTakenArgument { };

// Completion handlers with more than one argument also use this, and the Swift closure constructor
// rejects them.
template<typename... In> struct SwiftCompletionHandlerArgument {
    // Swift cannot use void as an associated type, so the tag stands in for it.
    using Type = SwiftNoArgument;
    using Passing = SwiftNoArgument;
};

template<typename In> struct SwiftCompletionHandlerArgument<In> {
    using Type = std::remove_cvref_t<In>;
    // This must not require a complete type, since it is instantiated with the CompletionHandler. That
    // is why it goes by the parameter's declaration, which passArgumentToSwift() static-asserts is an
    // rvalue reference exactly when the type is not copyable.
    using Passing = std::conditional_t<std::is_rvalue_reference_v<In>, SwiftTakenArgument, SwiftCopiedArgument>;
};

// A Function has a slot for each parameter and one for its result. Swift gets an argument, or gives the result, by
// calling its slot, so Swift's importer decides what a closure takes and returns.

// Swift doesn't check a slot against its protocol, so each has an `ImportCheck` that the `CxxFunction` initializers
// require to be `BitwiseCopyable`. It is one only if Swift imports the slot's type the way C++ assumes.

// The slot of a parameter or result that Swift can't use, which leaves the Function without a closure initializer.
struct SwiftUnsupported { };

// Swift drops a pointer's nullability in a type alias. It also compiles C++ with ARC, which makes a raw Objective-C
// pointer `__strong`, so the callable isn't the type that non-ARC Objective-C++ calls through.
#ifdef __OBJC__
template<typename T> inline constexpr bool SwiftIsRawPointer = std::is_pointer_v<T> || (std::is_convertible_v<T, id> && !std::is_class_v<T>);
#else
template<typename T> inline constexpr bool SwiftIsRawPointer = std::is_pointer_v<T>;
#endif

// For an argument C++ gives away. C++ still destroys what is left of it.
template<typename T>
class SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxArgumentSlot) SwiftMovedArgumentSlot {
public:
    using Argument = T;
    // A pointer, unless Swift imports T as a reference type.
    using ImportCheck = const T*;

    explicit SwiftMovedArgumentSlot(void* WTF_NONNULL argument)
        : m_argument(argument) { }

    T take() const { return static_cast<T&&>(*static_cast<T*>(m_argument)); }

private:
    void* WTF_NONNULL m_argument;
};

// For an argument C++ keeps and copies for Swift.
template<typename T>
class SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxArgumentSlot) SwiftCopiedArgumentSlot {
public:
    using Argument = T;
    // A pointer, unless Swift imports T as a reference type.
    using ImportCheck = const T*;

    explicit SwiftCopiedArgumentSlot(void* WTF_NONNULL argument)
        : m_argument(argument) { }

    T take() const { return *static_cast<const T*>(m_argument); }

private:
    void* WTF_NONNULL m_argument;
};

// For a trivially destructible argument. Swift releases the references it sees in one, which a C++ copy or move
// doesn't retain, so Swift makes the copy.
template<typename T>
class SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxBorrowedArgumentSlot) SwiftBorrowedArgumentSlot {
public:
    using Argument = T;
    // A pointer, unless Swift imports T as a reference type.
    using ImportCheck = const T*;

    explicit SwiftBorrowedArgumentSlot(void* WTF_NONNULL argument)
        : m_argument(argument) { }

    const T* WTF_NONNULL borrowed() const { return static_cast<const T*>(m_argument); }

private:
    void* WTF_NONNULL m_argument;
};

// For an argument C++ keeps, which Swift uses where it is: as a reference if Swift imports T as a reference type, and
// through a pointer otherwise.
template<typename T>
class SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxArgumentSlot) SwiftReferencedArgumentSlot {
public:
    using Argument = T* WTF_NONNULL;
    // Swift decides which of the two Argument is, so there is nothing to check.
    using ImportCheck = bool;

    explicit SwiftReferencedArgumentSlot(void* WTF_NONNULL argument)
        : m_argument(argument) { }

    T* WTF_NONNULL take() const SWIFT_RETURNS_UNRETAINED { return static_cast<T*>(m_argument); }

private:
    void* WTF_NONNULL m_argument;
};

// For a `T` or `T&&` parameter.
template<typename T> using SwiftValueArgumentSlot = std::conditional_t<SwiftIsRawPointer<T>, SwiftUnsupported,
    std::conditional_t<std::is_trivially_destructible_v<T>,
        std::conditional_t<std::is_copy_constructible_v<T>, SwiftBorrowedArgumentSlot<T>, SwiftUnsupported>,
        std::conditional_t<std::is_move_constructible_v<T>, SwiftMovedArgumentSlot<T>, SwiftUnsupported>>>;

template<typename In> struct SwiftArgumentSlotFor {
    using Type = SwiftValueArgumentSlot<In>;
};

template<typename T> struct SwiftArgumentSlotFor<T&&> {
    using Type = SwiftValueArgumentSlot<T>;
};

template<typename T> struct SwiftArgumentSlotFor<const T&> {
    using Type = std::conditional_t<SwiftIsRawPointer<T>, SwiftUnsupported,
        std::conditional_t<!std::is_copy_constructible_v<T>, SwiftReferencedArgumentSlot<const T>,
            std::conditional_t<std::is_trivially_destructible_v<T>, SwiftBorrowedArgumentSlot<T>, SwiftCopiedArgumentSlot<T>>>>;
};

template<typename T> struct SwiftArgumentSlotFor<T&> {
    using Type = std::conditional_t<SwiftIsRawPointer<T>, SwiftUnsupported, SwiftReferencedArgumentSlot<T>>;
};

// For a result, which C++ takes like any other value it is passed.
template<typename Out>
class SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxResultSlot) SwiftResultSlot {
public:
    using Result = Out;
    // C++ keeps only the bytes of a trivially destructible result, without retaining the references Swift sees in
    // them, so there must be none. Otherwise, a pointer, unless Swift imports Out as a reference type.
    using ImportCheck = std::conditional_t<std::is_trivially_destructible_v<Out>, Out, const Out*>;

    explicit SwiftResultSlot(void* WTF_NULLABLE result)
        : m_result(result) { }

    void put(Out value) const { static_cast<std::optional<Out>*>(m_result)->emplace(static_cast<Out&&>(value)); }

private:
    void* WTF_NULLABLE m_result;
};

// For a function that returns void. WTFFunction+Extras.swift has the rest of it.
class SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxResultSlot) SwiftVoidResultSlot {
public:
    explicit SwiftVoidResultSlot(void* WTF_NULLABLE result) { UNUSED_PARAM(result); }
};

template<typename Out> inline constexpr bool SwiftCanReturn = std::is_object_v<Out> && !std::is_const_v<Out> && !SwiftIsRawPointer<Out> && std::is_move_constructible_v<Out>;

template<typename Out> using SwiftResultSlotFor = std::conditional_t<std::is_void_v<Out>, SwiftVoidResultSlot,
    std::conditional_t<SwiftCanReturn<Out>, SwiftResultSlot<Out>, SwiftUnsupported>>;

// The slots of a function with these parameter and return types. Function only names this, because choosing the slots
// needs complete types.
template<typename Out, typename... In>
struct SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxClosureSignature) SwiftClosureSignature {
    // The `CxxFunction` Swift protocol has no initializer for more than two parameters.
    using Slot0 = SwiftUnsupported;
    using Slot1 = SwiftUnsupported;
    using ResultSlot = SwiftUnsupported;
};

template<typename Out>
struct SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxClosureSignature) SwiftClosureSignature<Out> {
    using Slot0 = SwiftNoArgument;
    using Slot1 = SwiftNoArgument;
    using ResultSlot = SwiftResultSlotFor<Out>;
};

template<typename Out, typename In0>
struct SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxClosureSignature) SwiftClosureSignature<Out, In0> {
    using Slot0 = typename SwiftArgumentSlotFor<In0>::Type;
    using Slot1 = SwiftNoArgument;
    using ResultSlot = SwiftResultSlotFor<Out>;
};

template<typename Out, typename In0, typename In1>
struct SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxClosureSignature) SwiftClosureSignature<Out, In0, In1> {
    using Slot0 = typename SwiftArgumentSlotFor<In0>::Type;
    using Slot1 = typename SwiftArgumentSlotFor<In1>::Type;
    using ResultSlot = SwiftResultSlotFor<Out>;
};
#endif

} // namespace WTF
