/*
 * Copyright (C) 2016-2019 Apple Inc. All rights reserved.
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

#include <memory>
#include <optional>
#include <type_traits>
#include <wtf/FastMalloc.h>
#include <wtf/Forward.h>
#include <wtf/SwiftBridging.h>
#include <wtf/SwiftClosureSupport.h>

// Swift can call these with a closure, which destroys a move-only argument twice. Swift uses `CxxFunction` instead.
#ifdef __swift__
#define WTF_UNAVAILABLE_IN_SWIFT __attribute__((availability(swift, unavailable, message="use CxxFunction's init(isolation:_:) or sendable(_:), if it supports this signature; a closure may need an explicit result type")))
#else
#define WTF_UNAVAILABLE_IN_SWIFT
#endif

namespace WTF {

namespace Detail {

class CallableWrapperAllocatorBase {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(CallableWrapperAllocatorBase);
public:
    virtual ~CallableWrapperAllocatorBase() { }
};

template<typename Out, typename... In>
class CallableWrapperBase : public CallableWrapperAllocatorBase {
public:
    virtual ~CallableWrapperBase() { }
    virtual Out call(In...) = 0;
};

template<typename, typename, typename...> class CallableWrapper;

template<typename CallableType, typename Out, typename... In>
class CallableWrapper : public CallableWrapperBase<Out, In...> {
public:
    explicit CallableWrapper(CallableType&& callable)
        : m_callable(WTF::move(callable)) { }
    CallableWrapper(const CallableWrapper&) = delete;
    CallableWrapper& operator=(const CallableWrapper&) = delete;
    // FIXME: Remove this suppression once rdar://190195858 is fixed.
    Out call(In... in) final { SUPPRESS_FORWARD_DECL_ARG return m_callable(std::forward<In>(in)...); }
private:
    CallableType m_callable;
};

} // namespace Detail

template<typename Out, typename... In> Function<Out(In...)> adopt(Detail::CallableWrapperBase<Out, In...>*);

template <typename Out, typename... In>
class SWIFT_CONFORMS_TO_PROTOCOL(wtf.CxxFunction) Function<Out(In...)> {
    WTF_DEPRECATED_MAKE_FAST_ALLOCATED(Function);
public:
    using Impl = Detail::CallableWrapperBase<Out, In...>;

#if defined(__swift__) && __swift__ >= 60400
    // The `CxxFunction` Swift protocol's associated type. Swift 6.3 can't use the protocol, and would import this for
    // every Function, choosing slots for parameter types that may be incomplete.
    using SwiftSignature = SwiftClosureSignature<Out, In...>;
#endif

    Function() = default;
    Function(std::nullptr_t) { }

    template<typename CallableType>
        requires (!(std::is_pointer_v<CallableType> && std::is_function_v<typename std::remove_pointer_t<CallableType>>) && std::is_rvalue_reference_v<CallableType&&>)
    Function(CallableType&& callable) WTF_UNAVAILABLE_IN_SWIFT
        : m_callableWrapper(makeCallableWrapper(std::forward<CallableType>(callable))) { }

    template<typename FunctionType>
        requires (std::is_pointer_v<FunctionType> && std::is_function_v<typename std::remove_pointer_t<FunctionType>>)
    Function(FunctionType f) WTF_UNAVAILABLE_IN_SWIFT
        : m_callableWrapper(makeCallableWrapper(std::forward<FunctionType>(f))) { }

#if defined(__APPLE__) && !defined(__swift__)
    // Always use C++ lambdas to create a WTF::Function in Objective-C++.
    Function(Out (^block)(In... args)) = delete;
#endif

#if defined(__swift__) && __swift__ >= 60400
    // This should only be called within the initializers of the `CxxFunction` protocol.
    Function(SwiftFunctionInvoke invoke, SwiftClosureDestroy destroy, SwiftClosureContext context) SWIFT_NAME(init(invoke:destroy:context:))
        : Function([invoke, owner = std::unique_ptr<void, SwiftClosureDestroy> { context, destroy }](In... arguments) -> Out {
            return callSwift(invoke, owner.get(), std::forward<In>(arguments)...);
        })
    {
    }
#endif

    Out operator()(In... in) const
    {
        ASSERT(m_callableWrapper);
        // FIXME: Remove this suppression once rdar://190195858 is fixed.
        SUPPRESS_FORWARD_DECL_ARG return m_callableWrapper->call(std::forward<In>(in)...);
    }

    explicit operator bool() const { return !!m_callableWrapper; }

    template<typename CallableType>
        requires (!(std::is_pointer_v<CallableType> && std::is_function_v<typename std::remove_pointer_t<CallableType>>) && std::is_rvalue_reference_v<CallableType&&>)
    Function& operator=(CallableType&& callable)
    {
        m_callableWrapper = makeCallableWrapper(std::forward<CallableType>(callable));
        return *this;
    }

    template<typename FunctionType>
        requires (std::is_pointer_v<FunctionType> && std::is_function_v<typename std::remove_pointer_t<FunctionType>>)
    Function& operator=(FunctionType f)
    {
        m_callableWrapper = makeCallableWrapper(std::forward<FunctionType>(f));
        return *this;
    }

    Function& operator=(std::nullptr_t)
    {
        m_callableWrapper = nullptr;
        return *this;
    }

    [[nodiscard]] Impl* leak()
    {
        return m_callableWrapper.release();
    }

private:
#if defined(__swift__) && __swift__ >= 60400
    static Out callSwift(SwiftFunctionInvoke invoke, void* context, In&&... arguments)
    {
        // What the slots read. An array can't be empty, so a function with no parameters has an element nothing reads.
        void* addresses[sizeof...(In) ? sizeof...(In) : 1] = { const_cast<void*>(static_cast<const void*>(std::addressof(arguments)))... };
        if constexpr (std::is_void_v<Out>)
            invoke(context, addresses, nullptr);
        else if constexpr (std::is_same_v<SwiftResultSlotFor<Out>, SwiftUnsupported>) {
            // `CxxFunction` has no initializer for this result, so this is only here to compile for every Function.
            RELEASE_ASSERT_NOT_REACHED();
        } else {
            // The result's slot fills this in.
            std::optional<Out> result;
            invoke(context, addresses, &result);
            return WTF::move(*result);
        }
    }
#endif

    template<typename CallableType>
    static std::unique_ptr<Impl> makeCallableWrapper(CallableType&& callable)
    {
        using Wrapper = Detail::CallableWrapper<CallableType, Out, In...>;
        static_assert(std::is_same_v<typename Wrapper::WTFIsFastMallocAllocated, int>);
        // Construct the base unique_ptr directly so each callable type doesn't instantiate its own std::unique_ptr.
        return std::unique_ptr<Impl>(new Wrapper(std::forward<CallableType>(callable)));
    }

    enum AdoptTag { Adopt };
    Function(Impl* impl, AdoptTag)
        : m_callableWrapper(impl)
    {
    }

    friend Function adopt<Out, In...>(Impl*);

    std::unique_ptr<Impl> m_callableWrapper;
} SWIFT_SELF_CONTAINED;

template<typename Out, typename... In> Function<Out(In...)> adopt(Detail::CallableWrapperBase<Out, In...>* impl)
{
    return Function<Out(In...)>(impl, Function<Out(In...)>::Adopt);
}

} // namespace WTF
