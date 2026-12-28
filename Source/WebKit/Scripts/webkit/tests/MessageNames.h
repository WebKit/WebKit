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
    , TestWithSuperclass = 20
    , TestWithSuperclassAndWantsAsyncDispatch = 21
    , TestWithSuperclassAndWantsDispatch = 22
    , TestWithSwift = 23
    , TestWithSwiftConditionally = 24
    , TestWithSwiftConditionallyAndEnabledBy = 25
    , TestWithSwiftTypes = 26
    , TestWithSwiftTypesOptIn = 27
    , TestWithValidator = 28
    , TestWithWantsAsyncDispatch = 29
    , TestWithWantsDispatch = 30
    , TestWithWantsDispatchNoSyncMessages = 31
    , TestWithoutAttributes = 32
    , TestWithoutUsingIPCConnection = 33
    , IPC = 34
    , Invalid = 35
};

enum class MessageName : uint16_t {
#if USE(AVFOUNDATION)
    TestWithCVPixelBuffer_ReceiveCVPixelBufferReply = 0,
    TestWithCVPixelBuffer_SendCVPixelBuffer = 1,
#endif
    TestWithDeferSendingOption_MultipleIndices = 2,
    TestWithDeferSendingOption_NoIndices = 3,
    TestWithDeferSendingOption_NoOptions = 4,
    TestWithDeferSendingOption_OneIndex = 5,
    TestWithDispatchedFromAndTo_AlwaysEnabled = 6,
    TestWithDispatchedFromAndTo_UntrustedOrigin = 7,
    TestWithEnabledByAndConjunction_AlwaysEnabled = 8,
    TestWithEnabledByOrConjunction_AlwaysEnabled = 9,
    TestWithEnabledBy_AlwaysEnabled = 10,
    TestWithEnabledBy_ConditionallyEnabled = 11,
    TestWithEnabledBy_ConditionallyEnabledAnd = 12,
    TestWithEnabledBy_ConditionallyEnabledOr = 13,
#if PLATFORM(COCOA) || PLATFORM(GTK)
    TestWithIfMessage_LoadURL = 14,
#endif
    TestWithImageData_ReceiveImageDataReply = 15,
    TestWithImageData_SendBitmapOrText = 16,
    TestWithImageData_SendImageData = 17,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    TestWithLegacyReceiver_AddEvent = 18,
#endif
    TestWithLegacyReceiver_Close = 19,
    TestWithLegacyReceiver_CreatePluginReply = 20,
#if ENABLE(DEPRECATED_FEATURE)
    TestWithLegacyReceiver_DeprecatedOperation = 21,
#endif
#if PLATFORM(MAC)
    TestWithLegacyReceiver_DidCreateWebProcessConnection = 22,
#endif
    TestWithLegacyReceiver_DidReceivePolicyDecision = 23,
#if ENABLE(FEATURE_FOR_TESTING)
    TestWithLegacyReceiver_ExperimentalOperation = 24,
#endif
    TestWithLegacyReceiver_GetPluginsReply = 25,
#if PLATFORM(MAC)
    TestWithLegacyReceiver_InterpretKeyEventReply = 26,
#endif
#if ENABLE(TOUCH_EVENTS)
    TestWithLegacyReceiver_LoadSomething = 27,
    TestWithLegacyReceiver_LoadSomethingElse = 28,
#endif
    TestWithLegacyReceiver_LoadURL = 29,
    TestWithLegacyReceiver_OpaqueTypeSecurityAssertionReply = 30,
    TestWithLegacyReceiver_PreferencesDidChange = 31,
    TestWithLegacyReceiver_RunJavaScriptAlertReply = 32,
    TestWithLegacyReceiver_SendDoubleAndFloat = 33,
    TestWithLegacyReceiver_SendInts = 34,
    TestWithLegacyReceiver_SetVideoLayerID = 35,
    TestWithLegacyReceiver_TemplateTest = 36,
    TestWithLegacyReceiver_TestParameterAttributes = 37,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    TestWithLegacyReceiver_TouchEvent = 38,
#endif
    TestWithMultiLineExtendedAttributes_AlwaysEnabled = 39,
    TestWithMultipleDispatchedFrom_AlwaysEnabled = 40,
    TestWithSemaphore_ReceiveSemaphoreReply = 41,
    TestWithSemaphore_SendSemaphore = 42,
    TestWithSpanOfConst_TestSpanOfConstFloat = 43,
    TestWithSpanOfConst_TestSpanOfConstFloatSegments = 44,
    TestWithStreamBatched_SendString = 45,
    TestWithStreamBuffer_SendStreamBuffer = 46,
    TestWithStreamServerConnectionHandle_SendStreamServerConnection = 47,
    TestWithStreamSwiftEnabledBy_SendString = 48,
    TestWithStreamSwift_SendString = 49,
    TestWithStream_CallWithIdentifierReply = 50,
#if PLATFORM(COCOA)
    TestWithStream_SendMachSendRight = 51,
#endif
    TestWithStream_SendString = 52,
    TestWithStream_SendStringAsyncReply = 53,
    TestWithSuperclassAndWantsAsyncDispatch_LoadURL = 54,
    TestWithSuperclassAndWantsDispatch_LoadURL = 55,
    TestWithSuperclass_LoadURL = 56,
#if ENABLE(TEST_FEATURE)
    TestWithSuperclass_TestAsyncMessageAnyThreadReply = 57,
    TestWithSuperclass_TestAsyncMessageReply = 58,
    TestWithSuperclass_TestAsyncMessageWithConnectionReply = 59,
    TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply = 60,
    TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply = 61,
#endif
    TestWithSuperclass_TestMessageWithMessageName = 62,
    TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply = 63,
    TestWithSwiftConditionally_TestAsyncMessageReply = 64,
    TestWithSwiftTypesOptIn_CxxTypedMessageReply = 65,
    TestWithSwiftTypesOptIn_SwiftTypedMessageReply = 66,
    TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply = 67,
    TestWithSwiftTypes_MessageWithCxxTypesReply = 68,
    TestWithSwiftTypes_MessageWithEmptyReplyReply = 69,
    TestWithSwiftTypes_MessageWithMultipleRepliesReply = 70,
    TestWithSwiftTypes_MessageWithRefsReply = 71,
    TestWithSwiftTypes_MessageWithReplyReply = 72,
    TestWithSwiftTypes_MessageWithoutParameters = 73,
    TestWithSwiftTypes_MessageWithoutReply = 74,
    TestWithSwift_TestAsyncMessageReply = 75,
    TestWithSwift_TestMessageWithAliasedParameter = 76,
    TestWithSwift_TestMessageWithEmptyReplyReply = 77,
    TestWithSwift_TestThrowingMessageWithoutReply = 78,
    TestWithValidator_AlwaysEnabled = 79,
    TestWithValidator_EnabledIfPassValidation = 80,
    TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation = 81,
    TestWithValidator_MessageWithReplyReply = 82,
    TestWithWantsAsyncDispatch_TestMessage = 83,
    TestWithWantsDispatchNoSyncMessages_TestMessage = 84,
    TestWithWantsDispatch_TestMessage = 85,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_AddEvent = 86,
#endif
    TestWithoutAttributes_Close = 87,
    TestWithoutAttributes_CreatePluginReply = 88,
#if ENABLE(DEPRECATED_FEATURE)
    TestWithoutAttributes_DeprecatedOperation = 89,
#endif
#if PLATFORM(MAC)
    TestWithoutAttributes_DidCreateWebProcessConnection = 90,
#endif
    TestWithoutAttributes_DidReceivePolicyDecision = 91,
#if ENABLE(FEATURE_FOR_TESTING)
    TestWithoutAttributes_ExperimentalOperation = 92,
#endif
    TestWithoutAttributes_GetPluginsReply = 93,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEventReply = 94,
#endif
#if ENABLE(TOUCH_EVENTS)
    TestWithoutAttributes_LoadSomething = 95,
    TestWithoutAttributes_LoadSomethingElse = 96,
#endif
    TestWithoutAttributes_LoadURL = 97,
    TestWithoutAttributes_OpaqueTypeSecurityAssertionReply = 98,
    TestWithoutAttributes_PreferencesDidChange = 99,
    TestWithoutAttributes_RunJavaScriptAlertReply = 100,
    TestWithoutAttributes_SendDoubleAndFloat = 101,
    TestWithoutAttributes_SendInts = 102,
    TestWithoutAttributes_SetVideoLayerID = 103,
    TestWithoutAttributes_TemplateTest = 104,
    TestWithoutAttributes_TestParameterAttributes = 105,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_TouchEvent = 106,
#endif
    TestWithoutUsingIPCConnection_MessageWithArgument = 107,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply = 108,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply = 109,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument = 110,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply = 111,
    TestWithoutUsingIPCConnection_MessageWithoutArgument = 112,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply = 113,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply = 114,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument = 115,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply = 116,
    CancelAsyncReply = 117,
    CancelSyncMessageReply = 118,
#if PLATFORM(COCOA)
    InitializeConnection = 119,
#endif
    InitializeStreamClientConnection = 120,
    LegacySessionState = 121,
    ProcessOutOfStreamMessage = 122,
    SetStreamDestinationID = 123,
    SyncMessageReply = 124,
    FirstAsyncWithReply = 125,
    LastAsyncWithoutReply = FirstAsyncWithReply - 1,
#if USE(AVFOUNDATION)
    TestWithCVPixelBuffer_ReceiveCVPixelBuffer = 125,
#endif
    TestWithImageData_ReceiveImageData = 126,
    TestWithLegacyReceiver_CreatePlugin = 127,
    TestWithLegacyReceiver_GetPlugins = 128,
#if PLATFORM(MAC)
    TestWithLegacyReceiver_InterpretKeyEvent = 129,
#endif
    TestWithLegacyReceiver_OpaqueTypeSecurityAssertion = 130,
    TestWithLegacyReceiver_RunJavaScriptAlert = 131,
    TestWithSemaphore_ReceiveSemaphore = 132,
    TestWithStream_CallWithIdentifier = 133,
    TestWithStream_SendStringAsync = 134,
#if ENABLE(TEST_FEATURE)
    TestWithSuperclass_TestAsyncMessage = 135,
    TestWithSuperclass_TestAsyncMessageAnyThread = 136,
    TestWithSuperclass_TestAsyncMessageWithConnection = 137,
    TestWithSuperclass_TestAsyncMessageWithMultipleArguments = 138,
    TestWithSuperclass_TestAsyncMessageWithNoArguments = 139,
#endif
    TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage = 140,
    TestWithSwiftConditionally_TestAsyncMessage = 141,
    TestWithSwiftTypesOptIn_CxxTypedMessage = 142,
    TestWithSwiftTypesOptIn_SwiftTypedMessage = 143,
    TestWithSwiftTypes_MessageWithCxxTypes = 144,
    TestWithSwiftTypes_MessageWithEmptyReply = 145,
    TestWithSwiftTypes_MessageWithMultipleReplies = 146,
    TestWithSwiftTypes_MessageWithRefs = 147,
    TestWithSwiftTypes_MessageWithReply = 148,
    TestWithSwift_TestAsyncMessage = 149,
    TestWithSwift_TestMessageWithEmptyReply = 150,
    TestWithValidator_MessageWithReply = 151,
    TestWithoutAttributes_CreatePlugin = 152,
    TestWithoutAttributes_GetPlugins = 153,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEvent = 154,
#endif
    TestWithoutAttributes_OpaqueTypeSecurityAssertion = 155,
    TestWithoutAttributes_RunJavaScriptAlert = 156,
    FirstSynchronous = 157,
    LastAsynchronous = FirstSynchronous - 1,
    TestWithLegacyReceiver_GetPluginProcessConnection = 157,
    TestWithLegacyReceiver_TestMultipleAttributes = 158,
    TestWithStreamSwift_SendStringSync = 159,
#if PLATFORM(COCOA)
    TestWithStream_ReceiveMachSendRight = 160,
    TestWithStream_SendAndReceiveMachSendRight = 161,
#endif
    TestWithStream_SendStringSync = 162,
    TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage = 163,
    TestWithSuperclassAndWantsDispatch_TestSyncMessage = 164,
    TestWithSuperclass_TestSyncMessage = 165,
    TestWithSuperclass_TestSynchronousMessage = 166,
    TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage = 167,
    TestWithSwiftConditionally_TestSyncMessage = 168,
    TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage = 169,
    TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage = 170,
    TestWithSwiftTypes_SynchronousMessage = 171,
    TestWithSwiftTypes_SynchronousMessageWithoutParameters = 172,
    TestWithSwift_TestSyncMessage = 173,
    TestWithSwift_TestThrowingMessageWithReply = 174,
    TestWithWantsAsyncDispatch_TestSyncMessage = 175,
    TestWithWantsDispatch_TestSyncMessage = 176,
    TestWithoutAttributes_GetPluginProcessConnection = 177,
    TestWithoutAttributes_TestMultipleAttributes = 178,
    WrappedAsyncMessageForTesting = 179,
    Count = 180,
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
