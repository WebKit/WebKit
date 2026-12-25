/*
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include "WebKitSharedExportMacros.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <span>
#include <type_traits>
#include <wtf/EnumTraits.h>
#include <wtf/text/ASCIILiteral.h>

namespace IPC {

enum class ProcessName : uint8_t {
    UI,
    Networking,
    GPU,
    WebContent,
    Model,
    Unknown
};

enum class ReceiverName : uint8_t {
    TestWithCVPixelBuffer = 1
    , TestWithDeferSendingOption = 2
    , TestWithDispatchedFromAndTo = 3
    , TestWithEnabledBy = 4
    , TestWithEnabledByAndConjunction = 5
    , TestWithEnabledByOrConjunction = 6
    , TestWithIfMessage = 7
    , TestWithImageData = 8
    , TestWithLegacyReceiver = 9
    , TestWithMultiLineExtendedAttributes = 10
    , TestWithMultipleDispatchedFrom = 11
    , TestWithSemaphore = 12
    , TestWithSpanOfConst = 13
    , TestWithStream = 14
    , TestWithStreamBatched = 15
    , TestWithStreamBuffer = 16
    , TestWithStreamServerConnectionHandle = 17
    , TestWithStreamSwift = 18
    , TestWithStreamSwiftEnabledBy = 19
    , TestWithStreamSwiftTypes = 20
    , TestWithStreamSwiftTypesWeak = 21
    , TestWithSuperclass = 22
    , TestWithSuperclassAndWantsAsyncDispatch = 23
    , TestWithSuperclassAndWantsDispatch = 24
    , TestWithSwift = 25
    , TestWithSwiftConditionally = 26
    , TestWithSwiftConditionallyAndEnabledBy = 27
    , TestWithSwiftTypes = 28
    , TestWithSwiftTypesOptIn = 29
    , TestWithValidator = 30
    , TestWithWantsAsyncDispatch = 31
    , TestWithWantsDispatch = 32
    , TestWithWantsDispatchNoSyncMessages = 33
    , TestWithoutAttributes = 34
    , TestWithoutUsingIPCConnection = 35
    , IPC = 36
    , Invalid = 37
};

enum class MessageName : uint16_t {
#if USE(AVFOUNDATION)
    TestWithCVPixelBuffer_ReceiveCVPixelBufferReply,
    TestWithCVPixelBuffer_SendCVPixelBuffer,
#endif
    TestWithDeferSendingOption_MultipleIndices,
    TestWithDeferSendingOption_NoIndices,
    TestWithDeferSendingOption_NoOptions,
    TestWithDeferSendingOption_OneIndex,
    TestWithDispatchedFromAndTo_AlwaysEnabled,
    TestWithDispatchedFromAndTo_UntrustedOrigin,
    TestWithEnabledByAndConjunction_AlwaysEnabled,
    TestWithEnabledByOrConjunction_AlwaysEnabled,
    TestWithEnabledBy_AlwaysEnabled,
    TestWithEnabledBy_ConditionallyEnabled,
    TestWithEnabledBy_ConditionallyEnabledAnd,
    TestWithEnabledBy_ConditionallyEnabledOr,
#if PLATFORM(COCOA) || PLATFORM(GTK)
    TestWithIfMessage_LoadURL,
#endif
    TestWithImageData_ReceiveImageDataReply,
    TestWithImageData_SendBitmapOrText,
    TestWithImageData_SendImageData,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    TestWithLegacyReceiver_AddEvent,
#endif
    TestWithLegacyReceiver_Close,
    TestWithLegacyReceiver_CreatePluginReply,
#if ENABLE(DEPRECATED_FEATURE)
    TestWithLegacyReceiver_DeprecatedOperation,
#endif
#if PLATFORM(MAC)
    TestWithLegacyReceiver_DidCreateWebProcessConnection,
#endif
    TestWithLegacyReceiver_DidReceivePolicyDecision,
#if ENABLE(FEATURE_FOR_TESTING)
    TestWithLegacyReceiver_ExperimentalOperation,
#endif
    TestWithLegacyReceiver_GetPluginsReply,
#if PLATFORM(MAC)
    TestWithLegacyReceiver_InterpretKeyEventReply,
#endif
#if ENABLE(TOUCH_EVENTS)
    TestWithLegacyReceiver_LoadSomething,
    TestWithLegacyReceiver_LoadSomethingElse,
#endif
    TestWithLegacyReceiver_LoadURL,
    TestWithLegacyReceiver_OpaqueTypeSecurityAssertionReply,
    TestWithLegacyReceiver_PreferencesDidChange,
    TestWithLegacyReceiver_RunJavaScriptAlertReply,
    TestWithLegacyReceiver_SendDoubleAndFloat,
    TestWithLegacyReceiver_SendInts,
    TestWithLegacyReceiver_SetVideoLayerID,
    TestWithLegacyReceiver_TemplateTest,
    TestWithLegacyReceiver_TestParameterAttributes,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    TestWithLegacyReceiver_TouchEvent,
#endif
    TestWithMultiLineExtendedAttributes_AlwaysEnabled,
    TestWithMultipleDispatchedFrom_AlwaysEnabled,
    TestWithSemaphore_ReceiveSemaphoreReply,
    TestWithSemaphore_SendSemaphore,
    TestWithSpanOfConst_TestSpanOfConstFloat,
    TestWithSpanOfConst_TestSpanOfConstFloatSegments,
    TestWithStreamBatched_SendString,
    TestWithStreamBuffer_SendStreamBuffer,
    TestWithStreamServerConnectionHandle_SendStreamServerConnection,
    TestWithStreamSwiftEnabledBy_SendString,
    TestWithStreamSwiftTypesWeak_ComputeReply,
    TestWithStreamSwiftTypesWeak_SendValue,
    TestWithStreamSwiftTypes_DetectReply,
    TestWithStreamSwiftTypes_SendValue,
    TestWithStreamSwift_SendString,
    TestWithStream_CallWithIdentifierReply,
#if PLATFORM(COCOA)
    TestWithStream_SendMachSendRight,
#endif
    TestWithStream_SendString,
    TestWithStream_SendStringAsyncReply,
    TestWithSuperclassAndWantsAsyncDispatch_LoadURL,
    TestWithSuperclassAndWantsDispatch_LoadURL,
    TestWithSuperclass_LoadURL,
#if ENABLE(TEST_FEATURE)
    TestWithSuperclass_TestAsyncMessageAnyThreadReply,
    TestWithSuperclass_TestAsyncMessageReply,
    TestWithSuperclass_TestAsyncMessageWithConnectionReply,
    TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply,
    TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply,
#endif
    TestWithSuperclass_TestMessageWithMessageName,
    TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply,
    TestWithSwiftConditionally_TestAsyncMessageReply,
    TestWithSwiftTypesOptIn_CxxTypedMessageReply,
    TestWithSwiftTypesOptIn_SwiftTypedMessageReply,
    TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply,
    TestWithSwiftTypes_MessageWithCxxTypesReply,
    TestWithSwiftTypes_MessageWithEmptyReplyReply,
    TestWithSwiftTypes_MessageWithMultipleRepliesReply,
    TestWithSwiftTypes_MessageWithRefsReply,
    TestWithSwiftTypes_MessageWithReplyReply,
    TestWithSwiftTypes_MessageWithoutParameters,
    TestWithSwiftTypes_MessageWithoutReply,
    TestWithSwift_TestAsyncMessageReply,
    TestWithSwift_TestMessageWithAliasedParameter,
    TestWithSwift_TestMessageWithEmptyReplyReply,
    TestWithSwift_TestThrowingMessageWithoutReply,
    TestWithValidator_AlwaysEnabled,
    TestWithValidator_EnabledIfPassValidation,
    TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation,
    TestWithValidator_MessageWithReplyReply,
    TestWithWantsAsyncDispatch_TestMessage,
    TestWithWantsDispatchNoSyncMessages_TestMessage,
    TestWithWantsDispatch_TestMessage,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_AddEvent,
#endif
    TestWithoutAttributes_Close,
    TestWithoutAttributes_CreatePluginReply,
#if ENABLE(DEPRECATED_FEATURE)
    TestWithoutAttributes_DeprecatedOperation,
#endif
#if PLATFORM(MAC)
    TestWithoutAttributes_DidCreateWebProcessConnection,
#endif
    TestWithoutAttributes_DidReceivePolicyDecision,
#if ENABLE(FEATURE_FOR_TESTING)
    TestWithoutAttributes_ExperimentalOperation,
#endif
    TestWithoutAttributes_GetPluginsReply,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEventReply,
#endif
#if ENABLE(TOUCH_EVENTS)
    TestWithoutAttributes_LoadSomething,
    TestWithoutAttributes_LoadSomethingElse,
#endif
    TestWithoutAttributes_LoadURL,
    TestWithoutAttributes_OpaqueTypeSecurityAssertionReply,
    TestWithoutAttributes_PreferencesDidChange,
    TestWithoutAttributes_RunJavaScriptAlertReply,
    TestWithoutAttributes_SendDoubleAndFloat,
    TestWithoutAttributes_SendInts,
    TestWithoutAttributes_SetVideoLayerID,
    TestWithoutAttributes_TemplateTest,
    TestWithoutAttributes_TestParameterAttributes,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_TouchEvent,
#endif
    TestWithoutUsingIPCConnection_MessageWithArgument,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply,
    TestWithoutUsingIPCConnection_MessageWithoutArgument,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply,
    CancelAsyncReply,
    CancelSyncMessageReply,
#if PLATFORM(COCOA)
    InitializeConnection,
#endif
    InitializeStreamClientConnection,
    LegacySessionState,
    ProcessOutOfStreamMessage,
    SetStreamDestinationID,
    SyncMessageReply,
    FirstAsyncWithReply,
    LastAsyncWithoutReply = FirstAsyncWithReply - 1,
#if USE(AVFOUNDATION)
    TestWithCVPixelBuffer_ReceiveCVPixelBuffer,
#endif
    TestWithImageData_ReceiveImageData,
    TestWithLegacyReceiver_CreatePlugin,
    TestWithLegacyReceiver_GetPlugins,
#if PLATFORM(MAC)
    TestWithLegacyReceiver_InterpretKeyEvent,
#endif
    TestWithLegacyReceiver_OpaqueTypeSecurityAssertion,
    TestWithLegacyReceiver_RunJavaScriptAlert,
    TestWithSemaphore_ReceiveSemaphore,
    TestWithStreamSwiftTypesWeak_Compute,
    TestWithStreamSwiftTypes_Detect,
    TestWithStream_CallWithIdentifier,
    TestWithStream_SendStringAsync,
#if ENABLE(TEST_FEATURE)
    TestWithSuperclass_TestAsyncMessage,
    TestWithSuperclass_TestAsyncMessageAnyThread,
    TestWithSuperclass_TestAsyncMessageWithConnection,
    TestWithSuperclass_TestAsyncMessageWithMultipleArguments,
    TestWithSuperclass_TestAsyncMessageWithNoArguments,
#endif
    TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage,
    TestWithSwiftConditionally_TestAsyncMessage,
    TestWithSwiftTypesOptIn_CxxTypedMessage,
    TestWithSwiftTypesOptIn_SwiftTypedMessage,
    TestWithSwiftTypes_MessageWithCxxTypes,
    TestWithSwiftTypes_MessageWithEmptyReply,
    TestWithSwiftTypes_MessageWithMultipleReplies,
    TestWithSwiftTypes_MessageWithRefs,
    TestWithSwiftTypes_MessageWithReply,
    TestWithSwift_TestAsyncMessage,
    TestWithSwift_TestMessageWithEmptyReply,
    TestWithValidator_MessageWithReply,
    TestWithoutAttributes_CreatePlugin,
    TestWithoutAttributes_GetPlugins,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEvent,
#endif
    TestWithoutAttributes_OpaqueTypeSecurityAssertion,
    TestWithoutAttributes_RunJavaScriptAlert,
    FirstSynchronous,
    LastAsynchronous = FirstSynchronous - 1,
    TestWithLegacyReceiver_GetPluginProcessConnection,
    TestWithLegacyReceiver_TestMultipleAttributes,
    TestWithStreamSwift_SendStringSync,
#if PLATFORM(COCOA)
    TestWithStream_ReceiveMachSendRight,
    TestWithStream_SendAndReceiveMachSendRight,
#endif
    TestWithStream_SendStringSync,
    TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage,
    TestWithSuperclassAndWantsDispatch_TestSyncMessage,
    TestWithSuperclass_TestSyncMessage,
    TestWithSuperclass_TestSynchronousMessage,
    TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage,
    TestWithSwiftConditionally_TestSyncMessage,
    TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage,
    TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage,
    TestWithSwiftTypes_SynchronousMessage,
    TestWithSwiftTypes_SynchronousMessageWithoutParameters,
    TestWithSwift_TestSyncMessage,
    TestWithSwift_TestThrowingMessageWithReply,
    TestWithWantsAsyncDispatch_TestSyncMessage,
    TestWithWantsDispatch_TestSyncMessage,
    TestWithoutAttributes_GetPluginProcessConnection,
    TestWithoutAttributes_TestMultipleAttributes,
    WrappedAsyncMessageForTesting,
    Count,
    Invalid = Count,
    Last = Count - 1
};

namespace Detail {
struct MessageDescription {
    const char* description;
    MessageName name;
    ReceiverName receiverName;
    bool messageAllowedWhenWaitingForSyncReply : 1;
    bool messageAllowedWhenWaitingForUnboundedSyncReply : 1;
    bool isAsyncReply : 1;
    ProcessName dispatchedFrom;
    ProcessName dispatchedTo;
};
}

// The messages that a process sends or receives, ending with the entry for MessageName::Invalid.
struct MessageTable {
    std::span<const Detail::MessageDescription> descriptions;
    // The entry in descriptions for each MessageName. The complete table has none: its entries are in MessageName order.
    std::span<const uint16_t> indices;
};

const MessageTable& completeMessageTable();
const MessageTable& gpuProcessMessageTable();
const MessageTable& networkProcessMessageTable();
#if ENABLE(MODEL_PROCESS)
const MessageTable& modelProcessMessageTable();
#endif

// Installs the table this process looks messages up in. A lookup before the first install crashes.
WEBKIT_SHARED_EXPORT void setMessageTable(const MessageTable&);

namespace Detail {
WEBKIT_SHARED_EXPORT extern std::atomic<const MessageTable*> installedMessageTable;
[[noreturn]] WEBKIT_SHARED_EXPORT void messageTableNotInstalled();

inline const MessageDescription& messageDescription(MessageName messageName)
{
    auto* table = installedMessageTable.load(std::memory_order_relaxed);
    if (!table) [[unlikely]]
        messageTableNotInstalled();
    auto index = static_cast<size_t>(std::min(messageName, MessageName::Last));
    return table->descriptions[table->indices.empty() ? index : table->indices[index]];
}
}

inline ReceiverName receiverName(MessageName messageName)
{
    return Detail::messageDescription(messageName).receiverName;
}

inline ASCIILiteral description(MessageName messageName)
{
    return ASCIILiteral::fromLiteralUnsafe(Detail::messageDescription(messageName).description);
}

inline bool messageAllowedWhenWaitingForSyncReply(MessageName messageName)
{
    return Detail::messageDescription(messageName).messageAllowedWhenWaitingForSyncReply;
}

inline bool messageAllowedWhenWaitingForUnboundedSyncReply(MessageName messageName)
{
    return Detail::messageDescription(messageName).messageAllowedWhenWaitingForUnboundedSyncReply;
}

inline bool messageIsReplyToAsyncWithReply(MessageName messageName)
{
    return Detail::messageDescription(messageName).isAsyncReply;
}

constexpr bool messageIsSync(MessageName name)
{
    return name >= MessageName::FirstSynchronous;
}

constexpr bool messageIsAsyncWithReply(MessageName name)
{
    return name >= MessageName::FirstAsyncWithReply && name < MessageName::FirstSynchronous;
}

ASCIILiteral processLiteral(ProcessName);
ASCIILiteral dispatchedFrom(MessageName);
ASCIILiteral dispatchedTo(MessageName);

} // namespace IPC

namespace WTF {

template<> constexpr bool isValidEnum<IPC::MessageName>(std::underlying_type_t<IPC::MessageName> messageName)
{
    return messageName <= std::to_underlying(IPC::MessageName::Last);
}

} // namespace WTF
