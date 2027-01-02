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
    , TestWithStringImpl = 20
    , TestWithSuperclass = 21
    , TestWithSuperclassAndWantsAsyncDispatch = 22
    , TestWithSuperclassAndWantsDispatch = 23
    , TestWithSwift = 24
    , TestWithSwiftConditionally = 25
    , TestWithSwiftConditionallyAndEnabledBy = 26
    , TestWithSwiftTypes = 27
    , TestWithSwiftTypesOptIn = 28
    , TestWithValidator = 29
    , TestWithWantsAsyncDispatch = 30
    , TestWithWantsDispatch = 31
    , TestWithWantsDispatchNoSyncMessages = 32
    , TestWithoutAttributes = 33
    , TestWithoutUsingIPCConnection = 34
    , IPC = 35
    , Invalid = 36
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
    TestWithStringImpl_TestStringImpl = 54,
    TestWithStringImpl_TestStringImplWithReplyReply = 55,
    TestWithSuperclassAndWantsAsyncDispatch_LoadURL = 56,
    TestWithSuperclassAndWantsDispatch_LoadURL = 57,
    TestWithSuperclass_LoadURL = 58,
#if ENABLE(TEST_FEATURE)
    TestWithSuperclass_TestAsyncMessageAnyThreadReply = 59,
    TestWithSuperclass_TestAsyncMessageReply = 60,
    TestWithSuperclass_TestAsyncMessageWithConnectionReply = 61,
    TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply = 62,
    TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply = 63,
#endif
    TestWithSuperclass_TestMessageWithMessageName = 64,
    TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply = 65,
    TestWithSwiftConditionally_TestAsyncMessageReply = 66,
    TestWithSwiftTypesOptIn_CxxTypedMessageReply = 67,
    TestWithSwiftTypesOptIn_SwiftTypedMessageReply = 68,
    TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply = 69,
    TestWithSwiftTypes_MessageWithCxxTypesReply = 70,
    TestWithSwiftTypes_MessageWithEmptyReplyReply = 71,
    TestWithSwiftTypes_MessageWithMultipleRepliesReply = 72,
    TestWithSwiftTypes_MessageWithRefsReply = 73,
    TestWithSwiftTypes_MessageWithReplyReply = 74,
    TestWithSwiftTypes_MessageWithoutParameters = 75,
    TestWithSwiftTypes_MessageWithoutReply = 76,
    TestWithSwift_TestAsyncMessageReply = 77,
    TestWithSwift_TestMessageWithAliasedParameter = 78,
    TestWithSwift_TestMessageWithEmptyReplyReply = 79,
    TestWithSwift_TestThrowingMessageWithoutReply = 80,
    TestWithValidator_AlwaysEnabled = 81,
    TestWithValidator_EnabledIfPassValidation = 82,
    TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation = 83,
    TestWithValidator_MessageWithReplyReply = 84,
    TestWithWantsAsyncDispatch_TestMessage = 85,
    TestWithWantsDispatchNoSyncMessages_TestMessage = 86,
    TestWithWantsDispatch_TestMessage = 87,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_AddEvent = 88,
#endif
    TestWithoutAttributes_Close = 89,
    TestWithoutAttributes_CreatePluginReply = 90,
#if ENABLE(DEPRECATED_FEATURE)
    TestWithoutAttributes_DeprecatedOperation = 91,
#endif
#if PLATFORM(MAC)
    TestWithoutAttributes_DidCreateWebProcessConnection = 92,
#endif
    TestWithoutAttributes_DidReceivePolicyDecision = 93,
#if ENABLE(FEATURE_FOR_TESTING)
    TestWithoutAttributes_ExperimentalOperation = 94,
#endif
    TestWithoutAttributes_GetPluginsReply = 95,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEventReply = 96,
#endif
#if ENABLE(TOUCH_EVENTS)
    TestWithoutAttributes_LoadSomething = 97,
    TestWithoutAttributes_LoadSomethingElse = 98,
#endif
    TestWithoutAttributes_LoadURL = 99,
    TestWithoutAttributes_OpaqueTypeSecurityAssertionReply = 100,
    TestWithoutAttributes_PreferencesDidChange = 101,
    TestWithoutAttributes_RunJavaScriptAlertReply = 102,
    TestWithoutAttributes_SendDoubleAndFloat = 103,
    TestWithoutAttributes_SendInts = 104,
    TestWithoutAttributes_SetVideoLayerID = 105,
    TestWithoutAttributes_TemplateTest = 106,
    TestWithoutAttributes_TestParameterAttributes = 107,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_TouchEvent = 108,
#endif
    TestWithoutUsingIPCConnection_MessageWithArgument = 109,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply = 110,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply = 111,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument = 112,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply = 113,
    TestWithoutUsingIPCConnection_MessageWithoutArgument = 114,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply = 115,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply = 116,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument = 117,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply = 118,
    CancelAsyncReply = 119,
    CancelSyncMessageReply = 120,
#if PLATFORM(COCOA)
    InitializeConnection = 121,
#endif
    InitializeStreamClientConnection = 122,
    LegacySessionState = 123,
    ProcessOutOfStreamMessage = 124,
    SetStreamDestinationID = 125,
    SyncMessageReply = 126,
    FirstAsyncWithReply = 127,
    LastAsyncWithoutReply = FirstAsyncWithReply - 1,
#if USE(AVFOUNDATION)
    TestWithCVPixelBuffer_ReceiveCVPixelBuffer = 127,
#endif
    TestWithImageData_ReceiveImageData = 128,
    TestWithLegacyReceiver_CreatePlugin = 129,
    TestWithLegacyReceiver_GetPlugins = 130,
#if PLATFORM(MAC)
    TestWithLegacyReceiver_InterpretKeyEvent = 131,
#endif
    TestWithLegacyReceiver_OpaqueTypeSecurityAssertion = 132,
    TestWithLegacyReceiver_RunJavaScriptAlert = 133,
    TestWithSemaphore_ReceiveSemaphore = 134,
    TestWithStream_CallWithIdentifier = 135,
    TestWithStream_SendStringAsync = 136,
    TestWithStringImpl_TestStringImplWithReply = 137,
#if ENABLE(TEST_FEATURE)
    TestWithSuperclass_TestAsyncMessage = 138,
    TestWithSuperclass_TestAsyncMessageAnyThread = 139,
    TestWithSuperclass_TestAsyncMessageWithConnection = 140,
    TestWithSuperclass_TestAsyncMessageWithMultipleArguments = 141,
    TestWithSuperclass_TestAsyncMessageWithNoArguments = 142,
#endif
    TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage = 143,
    TestWithSwiftConditionally_TestAsyncMessage = 144,
    TestWithSwiftTypesOptIn_CxxTypedMessage = 145,
    TestWithSwiftTypesOptIn_SwiftTypedMessage = 146,
    TestWithSwiftTypes_MessageWithCxxTypes = 147,
    TestWithSwiftTypes_MessageWithEmptyReply = 148,
    TestWithSwiftTypes_MessageWithMultipleReplies = 149,
    TestWithSwiftTypes_MessageWithRefs = 150,
    TestWithSwiftTypes_MessageWithReply = 151,
    TestWithSwift_TestAsyncMessage = 152,
    TestWithSwift_TestMessageWithEmptyReply = 153,
    TestWithValidator_MessageWithReply = 154,
    TestWithoutAttributes_CreatePlugin = 155,
    TestWithoutAttributes_GetPlugins = 156,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEvent = 157,
#endif
    TestWithoutAttributes_OpaqueTypeSecurityAssertion = 158,
    TestWithoutAttributes_RunJavaScriptAlert = 159,
    FirstSynchronous = 160,
    LastAsynchronous = FirstSynchronous - 1,
    TestWithLegacyReceiver_GetPluginProcessConnection = 160,
    TestWithLegacyReceiver_TestMultipleAttributes = 161,
    TestWithStreamSwift_SendStringSync = 162,
#if PLATFORM(COCOA)
    TestWithStream_ReceiveMachSendRight = 163,
    TestWithStream_SendAndReceiveMachSendRight = 164,
#endif
    TestWithStream_SendStringSync = 165,
    TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage = 166,
    TestWithSuperclassAndWantsDispatch_TestSyncMessage = 167,
    TestWithSuperclass_TestSyncMessage = 168,
    TestWithSuperclass_TestSynchronousMessage = 169,
    TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage = 170,
    TestWithSwiftConditionally_TestSyncMessage = 171,
    TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage = 172,
    TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage = 173,
    TestWithSwiftTypes_SynchronousMessage = 174,
    TestWithSwiftTypes_SynchronousMessageWithoutParameters = 175,
    TestWithSwift_TestSyncMessage = 176,
    TestWithSwift_TestThrowingMessageWithReply = 177,
    TestWithWantsAsyncDispatch_TestSyncMessage = 178,
    TestWithWantsDispatch_TestSyncMessage = 179,
    TestWithoutAttributes_GetPluginProcessConnection = 180,
    TestWithoutAttributes_TestMultipleAttributes = 181,
    WrappedAsyncMessageForTesting = 182,
    Count = 183,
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

WEBKIT_SHARED_EXPORT const MessageTable& completeMessageTable();
WEBKIT_SHARED_EXPORT const MessageTable& gpuProcessMessageTable();
WEBKIT_SHARED_EXPORT const MessageTable& networkProcessMessageTable();
#if ENABLE(MODEL_PROCESS)
WEBKIT_SHARED_EXPORT const MessageTable& modelProcessMessageTable();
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
WEBKIT_SHARED_EXPORT ASCIILiteral dispatchedFrom(MessageName);
WEBKIT_SHARED_EXPORT ASCIILiteral dispatchedTo(MessageName);

} // namespace IPC

namespace WTF {

template<> constexpr bool isValidEnum<IPC::MessageName>(std::underlying_type_t<IPC::MessageName> messageName)
{
    return messageName <= std::to_underlying(IPC::MessageName::Last);
}

} // namespace WTF
