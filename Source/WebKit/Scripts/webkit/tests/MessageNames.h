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
    , TestWithSwiftIPC = 27
    , TestWithSwiftIPCEnabledBy = 28
    , TestWithSwiftIPCMessagesOnly = 29
    , TestWithSwiftIPCStream = 30
    , TestWithSwiftTypes = 31
    , TestWithSwiftTypesOptIn = 32
    , TestWithValidator = 33
    , TestWithWantsAsyncDispatch = 34
    , TestWithWantsDispatch = 35
    , TestWithWantsDispatchNoSyncMessages = 36
    , TestWithoutAttributes = 37
    , TestWithoutUsingIPCConnection = 38
    , IPC = 39
    , Invalid = 40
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
    TestWithSwiftIPCEnabledBy_GatedByEither = 67,
    TestWithSwiftIPCEnabledBy_GatedReply = 68,
    TestWithSwiftIPCEnabledBy_Plain = 69,
    TestWithSwiftIPCMessagesOnly_Notify = 70,
    TestWithSwiftIPCMessagesOnly_QueryReply = 71,
    TestWithSwiftIPCStream_Draw = 72,
    TestWithSwiftIPCStream_FinishReply = 73,
    TestWithSwiftIPCStream_SetLabel = 74,
#if ENABLE(TEST_CONDITION)
    TestWithSwiftIPC_Conditional = 75,
#endif
    TestWithSwiftIPC_Gated = 76,
    TestWithSwiftIPC_Init = 77,
    TestWithSwiftIPC_NoArguments = 78,
    TestWithSwiftIPC_OneArgument = 79,
    TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply = 80,
    TestWithSwiftIPC_WithAsyncReplyReply = 81,
    TestWithSwiftIPC_WithEmptyReplyReply = 82,
    TestWithSwiftIPC_WithKeywordNamesReply = 83,
    TestWithSwiftIPC_WithOptionalReply = 84,
    TestWithSwiftIPC_WithTwoRepliesReply = 85,
    TestWithSwiftIPC_WithTypesReply = 86,
    TestWithSwiftTypesOptIn_CxxTypedMessageReply = 87,
    TestWithSwiftTypesOptIn_SwiftTypedMessageReply = 88,
    TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply = 89,
    TestWithSwiftTypes_MessageWithCxxTypesReply = 90,
    TestWithSwiftTypes_MessageWithEmptyReplyReply = 91,
    TestWithSwiftTypes_MessageWithMultipleRepliesReply = 92,
    TestWithSwiftTypes_MessageWithRefsReply = 93,
    TestWithSwiftTypes_MessageWithReplyReply = 94,
    TestWithSwiftTypes_MessageWithoutParameters = 95,
    TestWithSwiftTypes_MessageWithoutReply = 96,
    TestWithSwift_TestAsyncMessageReply = 97,
    TestWithSwift_TestMessageWithAliasedParameter = 98,
    TestWithSwift_TestMessageWithEmptyReplyReply = 99,
    TestWithSwift_TestThrowingMessageWithoutReply = 100,
    TestWithValidator_AlwaysEnabled = 101,
    TestWithValidator_EnabledIfPassValidation = 102,
    TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation = 103,
    TestWithValidator_MessageWithReplyReply = 104,
    TestWithWantsAsyncDispatch_TestMessage = 105,
    TestWithWantsDispatchNoSyncMessages_TestMessage = 106,
    TestWithWantsDispatch_TestMessage = 107,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_AddEvent = 108,
#endif
    TestWithoutAttributes_Close = 109,
    TestWithoutAttributes_CreatePluginReply = 110,
#if ENABLE(DEPRECATED_FEATURE)
    TestWithoutAttributes_DeprecatedOperation = 111,
#endif
#if PLATFORM(MAC)
    TestWithoutAttributes_DidCreateWebProcessConnection = 112,
#endif
    TestWithoutAttributes_DidReceivePolicyDecision = 113,
#if ENABLE(FEATURE_FOR_TESTING)
    TestWithoutAttributes_ExperimentalOperation = 114,
#endif
    TestWithoutAttributes_GetPluginsReply = 115,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEventReply = 116,
#endif
#if ENABLE(TOUCH_EVENTS)
    TestWithoutAttributes_LoadSomething = 117,
    TestWithoutAttributes_LoadSomethingElse = 118,
#endif
    TestWithoutAttributes_LoadURL = 119,
    TestWithoutAttributes_OpaqueTypeSecurityAssertionReply = 120,
    TestWithoutAttributes_PreferencesDidChange = 121,
    TestWithoutAttributes_RunJavaScriptAlertReply = 122,
    TestWithoutAttributes_SendDoubleAndFloat = 123,
    TestWithoutAttributes_SendInts = 124,
    TestWithoutAttributes_SetVideoLayerID = 125,
    TestWithoutAttributes_TemplateTest = 126,
    TestWithoutAttributes_TestParameterAttributes = 127,
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    TestWithoutAttributes_TouchEvent = 128,
#endif
    TestWithoutUsingIPCConnection_MessageWithArgument = 129,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply = 130,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply = 131,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument = 132,
    TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply = 133,
    TestWithoutUsingIPCConnection_MessageWithoutArgument = 134,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply = 135,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply = 136,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument = 137,
    TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply = 138,
    CancelAsyncReply = 139,
    CancelSyncMessageReply = 140,
#if PLATFORM(COCOA)
    InitializeConnection = 141,
#endif
    InitializeStreamClientConnection = 142,
    LegacySessionState = 143,
    ProcessOutOfStreamMessage = 144,
    SetStreamDestinationID = 145,
    SyncMessageReply = 146,
    FirstAsyncWithReply = 147,
    LastAsyncWithoutReply = FirstAsyncWithReply - 1,
#if USE(AVFOUNDATION)
    TestWithCVPixelBuffer_ReceiveCVPixelBuffer = 147,
#endif
    TestWithImageData_ReceiveImageData = 148,
    TestWithLegacyReceiver_CreatePlugin = 149,
    TestWithLegacyReceiver_GetPlugins = 150,
#if PLATFORM(MAC)
    TestWithLegacyReceiver_InterpretKeyEvent = 151,
#endif
    TestWithLegacyReceiver_OpaqueTypeSecurityAssertion = 152,
    TestWithLegacyReceiver_RunJavaScriptAlert = 153,
    TestWithSemaphore_ReceiveSemaphore = 154,
    TestWithStream_CallWithIdentifier = 155,
    TestWithStream_SendStringAsync = 156,
    TestWithStringImpl_TestStringImplWithReply = 157,
#if ENABLE(TEST_FEATURE)
    TestWithSuperclass_TestAsyncMessage = 158,
    TestWithSuperclass_TestAsyncMessageAnyThread = 159,
    TestWithSuperclass_TestAsyncMessageWithConnection = 160,
    TestWithSuperclass_TestAsyncMessageWithMultipleArguments = 161,
    TestWithSuperclass_TestAsyncMessageWithNoArguments = 162,
#endif
    TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage = 163,
    TestWithSwiftConditionally_TestAsyncMessage = 164,
    TestWithSwiftIPCEnabledBy_Gated = 165,
    TestWithSwiftIPCMessagesOnly_Query = 166,
    TestWithSwiftIPCStream_Finish = 167,
    TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine = 168,
    TestWithSwiftIPC_WithAsyncReply = 169,
    TestWithSwiftIPC_WithEmptyReply = 170,
    TestWithSwiftIPC_WithKeywordNames = 171,
    TestWithSwiftIPC_WithOptional = 172,
    TestWithSwiftIPC_WithTwoReplies = 173,
    TestWithSwiftIPC_WithTypes = 174,
    TestWithSwiftTypesOptIn_CxxTypedMessage = 175,
    TestWithSwiftTypesOptIn_SwiftTypedMessage = 176,
    TestWithSwiftTypes_MessageWithCxxTypes = 177,
    TestWithSwiftTypes_MessageWithEmptyReply = 178,
    TestWithSwiftTypes_MessageWithMultipleReplies = 179,
    TestWithSwiftTypes_MessageWithRefs = 180,
    TestWithSwiftTypes_MessageWithReply = 181,
    TestWithSwift_TestAsyncMessage = 182,
    TestWithSwift_TestMessageWithEmptyReply = 183,
    TestWithValidator_MessageWithReply = 184,
    TestWithoutAttributes_CreatePlugin = 185,
    TestWithoutAttributes_GetPlugins = 186,
#if PLATFORM(MAC)
    TestWithoutAttributes_InterpretKeyEvent = 187,
#endif
    TestWithoutAttributes_OpaqueTypeSecurityAssertion = 188,
    TestWithoutAttributes_RunJavaScriptAlert = 189,
    FirstSynchronous = 190,
    LastAsynchronous = FirstSynchronous - 1,
    TestWithLegacyReceiver_GetPluginProcessConnection = 190,
    TestWithLegacyReceiver_TestMultipleAttributes = 191,
    TestWithStreamSwift_SendStringSync = 192,
#if PLATFORM(COCOA)
    TestWithStream_ReceiveMachSendRight = 193,
    TestWithStream_SendAndReceiveMachSendRight = 194,
#endif
    TestWithStream_SendStringSync = 195,
    TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage = 196,
    TestWithSuperclassAndWantsDispatch_TestSyncMessage = 197,
    TestWithSuperclass_TestSyncMessage = 198,
    TestWithSuperclass_TestSynchronousMessage = 199,
    TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage = 200,
    TestWithSwiftConditionally_TestSyncMessage = 201,
    TestWithSwiftIPCStream_ReadBack = 202,
    TestWithSwiftIPCStream_ReadBackOutOfStream = 203,
    TestWithSwiftIPC_SynchronousEcho = 204,
    TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage = 205,
    TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage = 206,
    TestWithSwiftTypes_SynchronousMessage = 207,
    TestWithSwiftTypes_SynchronousMessageWithoutParameters = 208,
    TestWithSwift_TestSyncMessage = 209,
    TestWithSwift_TestThrowingMessageWithReply = 210,
    TestWithWantsAsyncDispatch_TestSyncMessage = 211,
    TestWithWantsDispatch_TestSyncMessage = 212,
    TestWithoutAttributes_GetPluginProcessConnection = 213,
    TestWithoutAttributes_TestMultipleAttributes = 214,
    WrappedAsyncMessageForTesting = 215,
    Count = 216,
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
