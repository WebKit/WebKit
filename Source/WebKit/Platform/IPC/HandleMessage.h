/*
 * Copyright (C) 2010-2016 Apple Inc. All rights reserved.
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

#include "ArgumentCoders.h"
#include "Logging.h"
#include "MessageArgumentDescriptions.h"
#include "MessageNames.h"
#include "StreamServerConnection.h"
#include "SwiftCoding.h"
#include <functional>
#include <wtf/Compiler.h>
#include <wtf/CompletionHandler.h>
#include <wtf/CoroutineUtilities.h>
#include <wtf/ProcessID.h>
#include <wtf/RefCountable.h>
#include <wtf/RuntimeApplicationChecks.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/TextStream.h>

namespace IPC {

class Connection;

// IPC message logging. Only enabled in DEBUG builds.
//
// Message argument values appear as "..." if no operator<<(TextStream&) is
// implemented for them.

constexpr unsigned loggingContainerSizeLimit = 200;

#if !LOG_DISABLED
enum class ForReply : bool { No, Yes };

template<typename C>
inline TextStream textStreamForLogging(const C& connection, MessageName messageName, void* object, ForReply forReply)
{
    TextStream stream(TextStream::LineMode::SingleLine, { }, loggingContainerSizeLimit);
    stream << '[';

    if constexpr(requires { connection.remoteProcessID(); }) {
        if (auto pid = connection.remoteProcessID())
            stream << pid << ' ';
    }

    switch (forReply) {
    case ForReply::No:
        stream << "-> "_s << processTypeDescription(processType()) << ' ' << getCurrentProcessID() << " receiver "_s << object << "] "_s << description(messageName);
        break;
    case ForReply::Yes:
        stream << "<- "_s << processTypeDescription(processType()) << ' ' << getCurrentProcessID() << "] "_s << description(messageName) << " Reply"_s;
        break;
    }

    return stream;
}
#endif

template<typename C, typename ArgsTuple, size_t... ArgsIndex>
void logMessageImpl(const C& connection, MessageName messageName, void* object, const ArgsTuple& args, std::index_sequence<ArgsIndex...>)
{
#if !LOG_DISABLED
    if (LOG_CHANNEL(IPCMessages).state != WTFLogChannelState::On)
        return;

    auto stream = textStreamForLogging(connection, messageName, object, ForReply::No);

    if (auto argumentDescriptions = messageArgumentDescriptions(messageName))
        (stream.dumpProperty((*argumentDescriptions)[ArgsIndex].name, ValueOrEllipsis(std::get<ArgsIndex>(args))), ...);

    LOG(IPCMessages, "%s", stream.release());
#else
    UNUSED_PARAM(connection);
    UNUSED_PARAM(messageName);
    UNUSED_PARAM(args);
#endif
}

template<typename C, typename ArgsTuple, typename ArgsIndices = std::make_index_sequence<std::tuple_size<ArgsTuple>::value>>
void logMessage(const C& connection, MessageName messageName, void* object, const ArgsTuple& args)
{
    logMessageImpl(connection, messageName, object, args, ArgsIndices());
}

template<typename C, typename... T>
void logReply(const C& connection, MessageName messageName, const T&... args)
{
#if !LOG_DISABLED
    if (!sizeof...(T))
        return;

    if (LOG_CHANNEL(IPCMessages).state != WTFLogChannelState::On)
        return;

    auto stream = textStreamForLogging(connection, messageName, nullptr, ForReply::Yes);

    unsigned argIndex = 0;
    if (auto argumentDescriptions = messageReplyArgumentDescriptions(messageName))
        (stream.dumpProperty((*argumentDescriptions)[argIndex++].name, ValueOrEllipsis(args)), ...);

    LOG(IPCMessages, "%s", stream.release());
#else
    UNUSED_PARAM(connection);
    UNUSED_PARAM(messageName);
    (UNUSED_PARAM(args), ...);
#endif
}

// Dispatch functions with no reply arguments.

template<typename T, typename U, typename MF, typename ArgsTuple>
void callMemberFunction(T* object, MF U::* function, ArgsTuple&& tuple)
{
    std::apply(
        [&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE (object->*function)(std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
}

// Dispatch functions with synchronous reply arguments.

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunction(T* object, MF U::* function, ArgsTuple&& tuple, CompletionHandler<CH>&& completionHandler)
{
    std::apply(
        [&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE (object->*function)(std::forward<decltype(args)>(args)..., WTF::move(completionHandler));
        }, std::forward<ArgsTuple>(tuple));
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunction(T* object, MF U::* function, ArgsTuple&& tuple, WTF::RefCountable<WTF::CompletionHandler<CH>>* completionHandler)
{
    std::apply(
        [&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE (object->*function)(std::forward<decltype(args)>(args)..., completionHandler);
        }, std::forward<ArgsTuple>(tuple));
}

// Dispatch functions with connection parameter with synchronous reply arguments.

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunction(T* object, MF U::* function, Connection& connection, ArgsTuple&& tuple, CompletionHandler<CH>&& completionHandler)
{
    std::apply(
        [&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE (object->*function)(connection, std::forward<decltype(args)>(args)..., WTF::move(completionHandler));
        }, std::forward<ArgsTuple>(tuple));
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CT, typename CH>
void callMemberFunction(T* object, MF U::* function, CT connection, ArgsTuple&& tuple, WTF::RefCountable<WTF::CompletionHandler<CH>>* completionHandler)
{
    std::apply(
        [&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE (object->*function)(connection, std::forward<decltype(args)>(args)..., completionHandler);
        }, std::forward<ArgsTuple>(tuple));
}

// Dispatch functions with connection parameter with no reply arguments.

template<typename T, typename U, typename MF, typename ArgsTuple, typename CT>
void callMemberFunction(T* object, MF U::* function, CT connection, ArgsTuple&& tuple)
{
    std::apply(
        [&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE (object->*function)(connection, std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
}

template<typename T, typename U, typename MF, typename ArgsTuple>
void callMemberFunctionCoroutine(T* object, MF U::* function, ArgsTuple&& tuple)
{
    [&] -> WTF::Task {
        Ref protectedObject { *object };
        co_await std::apply([&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
    }();
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CT>
void callMemberFunctionCoroutine(T* object, MF U::* function, CT connection, ArgsTuple&& tuple)
{
    [&] -> WTF::Task {
        Ref protectedObject { *object };
        co_await std::apply([&](auto&&... args) {
            // Use of object without protection is safe here since std::apply() runs synchronously.
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(connection, std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
    }();
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutine(T* object, MF U::* function, ArgsTuple&& tuple, CompletionHandler<CH>&& completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        completionHandler(co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple)));
    }(WTF::move(completionHandler));
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutine(T* object, MF U::* function, ArgsTuple&& tuple, WTF::RefCountable<WTF::CompletionHandler<CH>>* completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        completionHandler(co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple)));
    }(completionHandler);
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutine(T* object, MF U::* function, Connection& connection, ArgsTuple&& tuple, CompletionHandler<CH>&& completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        completionHandler(co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(connection, std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple)));
    }(WTF::move(completionHandler));
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutine(T* object, MF U::* function, Connection* connection, ArgsTuple&& tuple, WTF::RefCountable<WTF::CompletionHandler<CH>>* completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        completionHandler(co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(connection, std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple)));
    }(WTF::move(completionHandler));
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutineVoid(T* object, MF U::* function, ArgsTuple&& tuple, CompletionHandler<CH>&& completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
        completionHandler();
    }(WTF::move(completionHandler));
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutineVoid(T* object, MF U::* function, ArgsTuple&& tuple, WTF::RefCountable<WTF::CompletionHandler<CH>>* completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
        completionHandler();
    }(completionHandler);
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutineVoid(T* object, MF U::* function, Connection& connection, ArgsTuple&& tuple, CompletionHandler<CH>&& completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(connection, std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
        completionHandler();
    }(WTF::move(completionHandler));
}

template<typename T, typename U, typename MF, typename ArgsTuple, typename CH>
void callMemberFunctionCoroutineVoid(T* object, MF U::* function, Connection* connection, ArgsTuple&& tuple, WTF::RefCountable<WTF::CompletionHandler<CH>>* completionHandler)
{
    [&] (auto completionHandler) -> WTF::Task {
        Ref protectedObject { *object };
        // Use of object without protection is safe here since std::apply() runs synchronously and object is protected for the lifetime of the Task.
        co_await std::apply([&](auto&&... args) {
            SUPPRESS_UNCOUNTED_LAMBDA_CAPTURE return (object->*function)(connection, std::forward<decltype(args)>(args)...);
        }, std::forward<ArgsTuple>(tuple));
        completionHandler();
    }(completionHandler);
}

// MethodSignatureValidation template works on function types of message-handling methods,
// deducing the expected list of argument types that a given method is expecting along with
// properly handling the possible initial Connection& argument and the possible final
// CompletionHandler<>&& argument.
// Once the template instantiations traverse across the method's arguments, the MessageArguments
// type alias will present a tuple of method's expected argument types that the handleMessage()
// variants can use for validation against the argument types specified by the message.
// In case a CompletionHandler argument is present, the CompletionHandlerArguments type alias
// will hold a list of the handler's expected argument types that again can be used for validation
// against the message's specified reply types, and the CompletionHandlerType type alias will
// provide that exact CompletionHandler type to enable proper construction of the object.
// There are also facilities to deal with the slightly different arguments required to call
// Swift functions - makeConnectionArgument may turn an IPC::Connection& into a pointer,
// and wrapCompletionHandler/makeCompletionHandlerArgument may make the completion handler
// reference-counted.

template<typename MessageArgumentTypesTuple, typename MethodArgumentTypesTuple> struct MethodSignatureValidationImpl { };

template<typename... MessageArgumentTypes, typename MethodArgumentType, typename... MethodArgumentTypes>
struct MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<MethodArgumentType, MethodArgumentTypes...>>
    : MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes..., MethodArgumentType>, std::tuple<MethodArgumentTypes...>> { };

// For C++ handlers requiring a 'connection' argument, passed as a reference
template<typename... MessageArgumentTypes>
struct MethodSignatureValidationImpl<std::tuple<Connection&, MessageArgumentTypes...>, std::tuple<>>
: MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<>> {
    static constexpr bool expectsConnectionArgument = true;
    static std::reference_wrapper<Connection> makeConnectionArgument(Connection& connection)
    {
        return connection;
    }
};

// For Swift handlers requiring a 'connection' argument, passed as a pointer
template<typename... MessageArgumentTypes>
struct MethodSignatureValidationImpl<std::tuple<Connection*, MessageArgumentTypes...>, std::tuple<>>
: MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<>> {
    static constexpr bool expectsConnectionArgument = true;
    static Connection* makeConnectionArgument(Connection& connection)
    {
        return &connection;
    }
};

template<typename... MessageArgumentTypes>
struct MethodSignatureValidationImpl<std::tuple<StreamServerConnection*, MessageArgumentTypes...>, std::tuple<>>
: MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<>> {
    static constexpr bool expectsConnectionArgument = true;
    static StreamServerConnection* makeConnectionArgument(StreamServerConnection& connection)
    {
        return &connection;
    }
};

template<typename... MessageArgumentTypes>
struct MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<>> {
    static constexpr bool expectsConnectionArgument = false;
    using MessageArguments = std::tuple<std::remove_cvref_t<MessageArgumentTypes>...>;
    using CompletionHandlerType = void;
    static constexpr std::identity wrapCompletionHandler { };
    static constexpr std::identity unwrapCompletionHandler { };
};

// Properties, traits and conversions for C++ message handler functions
template<typename... MessageArgumentTypes, typename... CompletionHandlerArgumentTypes>
struct MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<CompletionHandler<void(CompletionHandlerArgumentTypes...)>&&>>
    : MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<>> {
    using CompletionHandlerArguments = std::tuple<std::remove_cvref_t<CompletionHandlerArgumentTypes>...>;
    using CompletionHandlerType = CompletionHandler<void(CompletionHandlerArgumentTypes...)>;
    static constexpr std::identity wrapCompletionHandler { };
    static constexpr std::identity unwrapCompletionHandler { };
};

// Properties, traits and conversions for Swift message handler functions
// (exposed over Swift/C++ interop)
template<typename... MessageArgumentTypes, typename... CompletionHandlerArgumentTypes>
struct MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<WTF::RefCountable<WTF::CompletionHandler<void(CompletionHandlerArgumentTypes...)>>*>>
    : MethodSignatureValidationImpl<std::tuple<MessageArgumentTypes...>, std::tuple<>> {
    using CompletionHandlerArguments = std::tuple<std::remove_cvref_t<CompletionHandlerArgumentTypes>...>;
    using CompletionHandlerType = CompletionHandler<void(CompletionHandlerArgumentTypes...)>;
    template<typename CH>
    static Ref<WTF::RefCountable<WTF::CompletionHandler<CH>>> wrapCompletionHandler(CompletionHandler<CH>&& handler)
    {
        return WTF::RefCountable<WTF::CompletionHandler<CH>>::create(WTF::move(handler));
    }

    template<typename CH>
    static WTF::RefCountable<CompletionHandler<CH>>* unwrapCompletionHandler(const Ref<WTF::RefCountable<CompletionHandler<CH>>>& completionHandler)
    {
        return completionHandler.ptr();
    }
};

template<typename FunctionType> struct MethodSignatureValidation { };

template<typename R, typename... MethodArgumentTypes>
struct MethodSignatureValidation<R(MethodArgumentTypes...)>
    : MethodSignatureValidationImpl<std::tuple<>, std::tuple<MethodArgumentTypes...>> {
    using ReturnType = R;
    static constexpr bool returnsVoid = std::is_same_v<R, void>;
    static constexpr bool returnsAwaitableVoid = std::is_same_v<R, Awaitable<void>>;
};

template<typename R, typename... MethodArgumentTypes>
struct MethodSignatureValidation<R(MethodArgumentTypes...) const>
    : MethodSignatureValidation<R(MethodArgumentTypes...)> {
    using ReturnType = R;
    static constexpr bool returnsVoid = std::is_same_v<R, void>;
    static constexpr bool returnsAwaitableVoid = std::is_same_v<R, Awaitable<void>>;
};

// Swift-generated C++ thunks are declared noexcept.
template<typename R, typename... MethodArgumentTypes>
struct MethodSignatureValidation<R(MethodArgumentTypes...) noexcept>
    : MethodSignatureValidation<R(MethodArgumentTypes...)> { };

template<typename R, typename... MethodArgumentTypes>
struct MethodSignatureValidation<R(MethodArgumentTypes...) const noexcept>
    : MethodSignatureValidation<R(MethodArgumentTypes...)> { };

template<typename> struct AwaitableReturnTuple;
template<> struct AwaitableReturnTuple<Awaitable<void>> {
    using Type = std::tuple<>;
    static constexpr bool hasParameters = false;
};
template<typename... T> struct AwaitableReturnTuple<Awaitable<T...>> {
    using Type = std::tuple<T...>;
    static constexpr bool hasParameters = true;
};

// Main dispatch functions

template<typename MessageType, typename C, typename T, typename U, typename MF>
void handleMessage(C& connection, Decoder& decoder, T* object, MF U::* function)
{
    using ValidationType = MethodSignatureValidation<MF>;
    static_assert(std::is_same_v<typename ValidationType::MessageArguments, typename MessageType::Arguments>);

    auto arguments = decoder.decode<typename MessageType::Arguments>();
    if (!arguments) [[unlikely]]
        return;

    logMessage(connection, MessageType::name(), object, *arguments);
    if constexpr (ValidationType::returnsAwaitableVoid) {
        if constexpr (ValidationType::expectsConnectionArgument)
            callMemberFunctionCoroutine(object, function, ValidationType::makeConnectionArgument(connection), WTF::move(*arguments));
        else
            callMemberFunctionCoroutine(object, function, WTF::move(*arguments));
    } else {
        if constexpr (ValidationType::expectsConnectionArgument)
            SUPPRESS_UNCOUNTED_ARG callMemberFunction(object, function, ValidationType::makeConnectionArgument(connection), WTF::move(*arguments));
        else
            callMemberFunction(object, function, WTF::move(*arguments));
    }
}

template<typename MessageType, typename T, typename U, typename MF>
void handleMessageWithoutUsingIPCConnection(Decoder& decoder, T* object, MF U::* function)
{
    using ValidationType = MethodSignatureValidation<MF>;
    static_assert(std::is_same_v<typename ValidationType::MessageArguments, typename MessageType::Arguments>);

    auto arguments = decoder.decode<typename MessageType::Arguments>();
    if (!arguments) [[unlikely]]
        return;

    callMemberFunction(object, function, WTF::move(*arguments));
}

template<typename MessageType, typename T, typename U, typename MF>
void handleMessageSynchronous(Connection& connection, Decoder& decoder, UniqueRef<Encoder>& replyEncoder, T* object, MF U::* function)
{
    using ValidationType = MethodSignatureValidation<MF>;
    static_assert(std::is_same_v<typename ValidationType::MessageArguments, typename MessageType::Arguments>);

    auto arguments = decoder.decode<typename MessageType::Arguments>();
    if (!arguments) [[unlikely]]
        return;

    static_assert(std::is_same_v<typename ValidationType::CompletionHandlerArguments, typename MessageType::ReplyArguments>);
    using CompletionHandlerType = typename ValidationType::CompletionHandlerType;

    logMessage(connection, MessageType::name(), object, *arguments);
    auto completionHandler = ValidationType::wrapCompletionHandler(CompletionHandlerType(
    [replyEncoder = WTF::move(replyEncoder), connection = protect(connection)] (auto&&... args) mutable {
        logReply(connection, MessageType::name(), args...);
        (replyEncoder.get() << ... << std::forward<decltype(args)>(args));
        connection->sendSyncReply(WTF::move(replyEncoder));
    }));

    if constexpr (ValidationType::expectsConnectionArgument) {
        SUPPRESS_UNCOUNTED_ARG callMemberFunction(object, function, ValidationType::makeConnectionArgument(connection), WTF::move(*arguments),
            ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
    } else {
        SUPPRESS_UNCOUNTED_ARG callMemberFunction(object, function, WTF::move(*arguments),
            ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
    }
}

template<typename MessageType, typename T, typename U, typename MF>
void handleMessageSynchronous(StreamServerConnection& connection, Decoder& decoder, T* object, MF U::* function)
{
    using ValidationType = MethodSignatureValidation<MF>;
    static_assert(std::is_same_v<typename ValidationType::MessageArguments, typename MessageType::Arguments>);

    auto arguments = decoder.decode<typename MessageType::Arguments>();
    if (!arguments) [[unlikely]]
        return;

    static_assert(std::is_same_v<typename ValidationType::CompletionHandlerArguments, typename MessageType::ReplyArguments>);
    using CompletionHandlerType = typename ValidationType::CompletionHandlerType;

    logMessage(connection, MessageType::name(), object, *arguments);
    auto completionHandler = ValidationType::wrapCompletionHandler(CompletionHandlerType(
    [syncRequestID = decoder.syncRequestID(), connection = protect(connection)] (auto&&... args) mutable {
        logReply(connection, MessageType::name(), args...);
        connection->sendSyncReply<MessageType>(syncRequestID, std::forward<decltype(args)>(args)...);
    }));

    if constexpr (ValidationType::expectsConnectionArgument) {
        SUPPRESS_UNCOUNTED_ARG callMemberFunction(object, function, ValidationType::makeConnectionArgument(connection), WTF::move(*arguments),
            ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
    } else {
        callMemberFunction(object, function, WTF::move(*arguments),
            ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
    }
}

template<typename MessageType, typename C, typename T, typename U, typename MF>
void handleMessageAsync(C& connection, Decoder& decoder, T* object, MF U::* function)
{
    using ValidationType = MethodSignatureValidation<MF>;
    static_assert(std::is_same_v<typename ValidationType::MessageArguments, typename MessageType::Arguments>);

    auto arguments = decoder.decode<typename MessageType::Arguments>();
    if (!arguments) [[unlikely]]
        return;

    if constexpr (ValidationType::returnsVoid)
        static_assert(std::is_same_v<typename ValidationType::CompletionHandlerArguments, typename MessageType::ReplyArguments>);
    else
        static_assert(std::is_same_v<typename AwaitableReturnTuple<typename ValidationType::ReturnType>::Type, typename MessageType::ReplyArguments>);

    using CompletionHandlerType = std::conditional_t<ValidationType::returnsVoid, typename ValidationType::CompletionHandlerType, typename MessageType::Reply>;

    logMessage(connection, MessageType::name(), object, *arguments);
    auto replyID = decoder.asyncReplyID();
    decoder.markHandled();
    auto completionHandler = ValidationType::wrapCompletionHandler(CompletionHandlerType(
        [replyID, connection = protect(connection)](auto&&... args) mutable {
            connection->template sendAsyncReply<MessageType>(replyID, std::forward<decltype(args)>(args)...);
        }, MessageType::callbackThread));
    if constexpr (ValidationType::returnsVoid) {
        if constexpr (ValidationType::expectsConnectionArgument) {
            SUPPRESS_UNCOUNTED_ARG callMemberFunction(object, function, ValidationType::makeConnectionArgument(connection), WTF::move(*arguments),
                ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
        } else
            callMemberFunction(object, function, WTF::move(*arguments),
                ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
    } else {
        if constexpr (AwaitableReturnTuple<typename ValidationType::ReturnType>::hasParameters) {
            if constexpr (ValidationType::expectsConnectionArgument) {
                callMemberFunctionCoroutine(object, function, connection, WTF::move(*arguments),
                    ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
            } else
                callMemberFunctionCoroutine(object, function, WTF::move(*arguments),
                    ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
        } else {
            if constexpr (ValidationType::expectsConnectionArgument) {
                callMemberFunctionCoroutineVoid(object, function, connection, WTF::move(*arguments),
                    ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
            } else
                callMemberFunctionCoroutineVoid(object, function, WTF::move(*arguments),
                    ValidationType::unwrapCompletionHandler(std::forward<decltype(completionHandler)>(completionHandler)));
        }
    }
}

template<typename MessageType, typename T, typename U, typename MF>
void handleMessageAsyncWithoutUsingIPCConnection(Decoder& decoder, Function<void(UniqueRef<Encoder>&&)>&& replyHandler, T* object, MF U::* function)
{
    using ValidationType = MethodSignatureValidation<MF>;
    static_assert(std::is_same_v<typename ValidationType::MessageArguments, typename MessageType::Arguments>);

    auto arguments = decoder.decode<typename MessageType::Arguments>();
    if (!arguments) [[unlikely]]
        return;

    static_assert(std::is_same_v<typename ValidationType::CompletionHandlerArguments, typename MessageType::ReplyArguments>);
    using CompletionHandlerType = typename ValidationType::CompletionHandlerType;

    CompletionHandlerType completionHandler {
        [destinationID = decoder.destinationID(), replyHandler = WTF::move(replyHandler), object = protect(*object)] (auto&&... args) mutable {
            auto encoder = makeUniqueRef<Encoder>(MessageType::asyncMessageReplyName(), destinationID);
            (encoder.get() << ... << std::forward<decltype(args)>(args));
            replyHandler(WTF::move(encoder));
        }, MessageType::callbackThread };

    callMemberFunction(object, function, WTF::move(*arguments), WTF::move(completionHandler));
}

template<typename MessageType, typename T, typename U, typename MF>
void handleMessageAsyncWithReplyID(Connection& connection, Decoder& decoder, T* object, MF U::* function)
{
    using ValidationType = MethodSignatureValidation<MF>;
    static_assert(std::is_same_v<typename ValidationType::MessageArguments, std::tuple<IPC::AsyncReplyID>>);

    logMessage(connection, MessageType::name(), object, std::tuple<>());
    static_assert(!ValidationType::expectsConnectionArgument);
    auto replyID = decoder.asyncReplyID();
    decoder.markHandled();
    callMemberFunction(object, function, std::tuple<IPC::AsyncReplyID>(replyID));
}

// Dispatch to Swift handlers of messages that take Swift types. The Swift dispatch function decodes the
// arguments itself, and returns false if they were malformed.

inline void markSwiftArgumentsInvalid(Decoder& decoder)
{
#if ENABLE(IPC_TESTING_API)
    decoder.setErrorString("Failed to decode the arguments of a message that takes Swift types"_s);
#endif
    decoder.markInvalid();
}

template<typename MessageType>
void encodeDefaultSwiftReply(Encoder& encoder)
{
    Connection::cancelReply<MessageType>([&encoder](auto&&... arguments) {
        (..., void(encoder << std::forward<decltype(arguments)>(arguments)));
    });
}

template<typename MessageType, typename T, typename U, typename MF>
void handleSwiftMessage(Connection& connection, Decoder& decoder, T* object, MF U::* function)
{
    NonEscapableBorrowLender<SwiftDecoder> swiftDecoderLender { decoder };
    SUPPRESS_UNCOUNTED_ARG if (!(object->*function)(&connection, swiftDecoderLender.view()))
        markSwiftArgumentsInvalid(decoder);
}

template<typename MessageType, typename T, typename U, typename MF>
void handleSwiftMessageAsync(Connection& connection, Decoder& decoder, T* object, MF U::* function)
{
    Ref replyEncoder = SwiftReplyEncoder::create(connection, makeUniqueRef<Encoder>(MessageType::asyncMessageReplyName(), decoder.asyncReplyID().toUInt64()), encodeDefaultSwiftReply<MessageType>);
    NonEscapableBorrowLender<SwiftDecoder> swiftDecoderLender { decoder };
    SUPPRESS_UNCOUNTED_ARG if (!(object->*function)(&connection, swiftDecoderLender.view(), replyEncoder.ptr())) {
        replyEncoder->discard();
        markSwiftArgumentsInvalid(decoder);
        return;
    }
    decoder.markHandled();
}

template<typename MessageType, typename T, typename U, typename MF>
void handleSwiftMessage(StreamServerConnection& connection, Decoder& decoder, T* object, MF U::* function)
{
    NonEscapableBorrowLender<SwiftDecoder> swiftDecoderLender { decoder };
    SUPPRESS_UNCOUNTED_ARG if (!(object->*function)(&connection, swiftDecoderLender.view()))
        markSwiftArgumentsInvalid(decoder);
}

template<typename MessageType, typename T, typename U, typename MF>
void handleSwiftMessageAsync(StreamServerConnection& connection, Decoder& decoder, T* object, MF U::* function)
{
    Ref replyEncoder = SwiftReplyEncoder::create(connection, makeUniqueRef<Encoder>(MessageType::asyncMessageReplyName(), decoder.asyncReplyID().toUInt64()), encodeDefaultSwiftReply<MessageType>);
    NonEscapableBorrowLender<SwiftDecoder> swiftDecoderLender { decoder };
    SUPPRESS_UNCOUNTED_ARG if (!(object->*function)(&connection, swiftDecoderLender.view(), replyEncoder.ptr())) {
        replyEncoder->discard();
        markSwiftArgumentsInvalid(decoder);
        return;
    }
    decoder.markHandled();
}

template<typename MessageType, typename T, typename U, typename MF>
void handleSwiftMessageSynchronous(Connection& connection, Decoder& decoder, UniqueRef<Encoder>& replyEncoder, T* object, MF U::* function)
{
    Ref swiftReplyEncoder = SwiftReplyEncoder::create(connection, WTF::move(replyEncoder), encodeDefaultSwiftReply<MessageType>);
    NonEscapableBorrowLender<SwiftDecoder> swiftDecoderLender { decoder };
    SUPPRESS_UNCOUNTED_ARG if (!(object->*function)(&connection, swiftDecoderLender.view(), swiftReplyEncoder.ptr())) {
        replyEncoder = makeUniqueRefFromNonNullUniquePtr(swiftReplyEncoder->discard());
        markSwiftArgumentsInvalid(decoder);
    }
}

} // namespace IPC
