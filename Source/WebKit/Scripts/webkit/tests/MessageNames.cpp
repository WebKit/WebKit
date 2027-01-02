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

#include "config.h"
#include "MessageNames.h"

namespace IPC {

static constexpr std::array<Detail::MessageDescription, static_cast<size_t>(MessageName::Count) + 1> completeMessageDescriptions {
#if USE(AVFOUNDATION)
    Detail::MessageDescription { "TestWithCVPixelBuffer_ReceiveCVPixelBufferReply", MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBufferReply, ReceiverName::TestWithCVPixelBuffer, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithCVPixelBuffer_SendCVPixelBuffer", MessageName::TestWithCVPixelBuffer_SendCVPixelBuffer, ReceiverName::TestWithCVPixelBuffer, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithDeferSendingOption_MultipleIndices", MessageName::TestWithDeferSendingOption_MultipleIndices, ReceiverName::TestWithDeferSendingOption, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithDeferSendingOption_NoIndices", MessageName::TestWithDeferSendingOption_NoIndices, ReceiverName::TestWithDeferSendingOption, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithDeferSendingOption_NoOptions", MessageName::TestWithDeferSendingOption_NoOptions, ReceiverName::TestWithDeferSendingOption, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithDeferSendingOption_OneIndex", MessageName::TestWithDeferSendingOption_OneIndex, ReceiverName::TestWithDeferSendingOption, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithDispatchedFromAndTo_AlwaysEnabled", MessageName::TestWithDispatchedFromAndTo_AlwaysEnabled, ReceiverName::TestWithDispatchedFromAndTo, false, false, false, ProcessName::WebContent, ProcessName::UI },
    Detail::MessageDescription { "TestWithDispatchedFromAndTo_UntrustedOrigin", MessageName::TestWithDispatchedFromAndTo_UntrustedOrigin, ReceiverName::TestWithDispatchedFromAndTo, false, false, false, ProcessName::WebContent, ProcessName::UI },
    Detail::MessageDescription { "TestWithEnabledByAndConjunction_AlwaysEnabled", MessageName::TestWithEnabledByAndConjunction_AlwaysEnabled, ReceiverName::TestWithEnabledByAndConjunction, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithEnabledByOrConjunction_AlwaysEnabled", MessageName::TestWithEnabledByOrConjunction_AlwaysEnabled, ReceiverName::TestWithEnabledByOrConjunction, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithEnabledBy_AlwaysEnabled", MessageName::TestWithEnabledBy_AlwaysEnabled, ReceiverName::TestWithEnabledBy, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithEnabledBy_ConditionallyEnabled", MessageName::TestWithEnabledBy_ConditionallyEnabled, ReceiverName::TestWithEnabledBy, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithEnabledBy_ConditionallyEnabledAnd", MessageName::TestWithEnabledBy_ConditionallyEnabledAnd, ReceiverName::TestWithEnabledBy, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithEnabledBy_ConditionallyEnabledOr", MessageName::TestWithEnabledBy_ConditionallyEnabledOr, ReceiverName::TestWithEnabledBy, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(COCOA) || PLATFORM(GTK)
    Detail::MessageDescription { "TestWithIfMessage_LoadURL", MessageName::TestWithIfMessage_LoadURL, ReceiverName::TestWithIfMessage, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithImageData_ReceiveImageDataReply", MessageName::TestWithImageData_ReceiveImageDataReply, ReceiverName::TestWithImageData, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithImageData_SendBitmapOrText", MessageName::TestWithImageData_SendBitmapOrText, ReceiverName::TestWithImageData, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithImageData_SendImageData", MessageName::TestWithImageData_SendImageData, ReceiverName::TestWithImageData, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    Detail::MessageDescription { "TestWithLegacyReceiver_AddEvent", MessageName::TestWithLegacyReceiver_AddEvent, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithLegacyReceiver_Close", MessageName::TestWithLegacyReceiver_Close, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_CreatePluginReply", MessageName::TestWithLegacyReceiver_CreatePluginReply, ReceiverName::TestWithLegacyReceiver, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#if ENABLE(DEPRECATED_FEATURE)
    Detail::MessageDescription { "TestWithLegacyReceiver_DeprecatedOperation", MessageName::TestWithLegacyReceiver_DeprecatedOperation, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
#if PLATFORM(MAC)
    Detail::MessageDescription { "TestWithLegacyReceiver_DidCreateWebProcessConnection", MessageName::TestWithLegacyReceiver_DidCreateWebProcessConnection, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithLegacyReceiver_DidReceivePolicyDecision", MessageName::TestWithLegacyReceiver_DidReceivePolicyDecision, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if ENABLE(FEATURE_FOR_TESTING)
    Detail::MessageDescription { "TestWithLegacyReceiver_ExperimentalOperation", MessageName::TestWithLegacyReceiver_ExperimentalOperation, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithLegacyReceiver_GetPluginsReply", MessageName::TestWithLegacyReceiver_GetPluginsReply, ReceiverName::TestWithLegacyReceiver, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(MAC)
    Detail::MessageDescription { "TestWithLegacyReceiver_InterpretKeyEventReply", MessageName::TestWithLegacyReceiver_InterpretKeyEventReply, ReceiverName::TestWithLegacyReceiver, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
#if ENABLE(TOUCH_EVENTS)
    Detail::MessageDescription { "TestWithLegacyReceiver_LoadSomething", MessageName::TestWithLegacyReceiver_LoadSomething, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_LoadSomethingElse", MessageName::TestWithLegacyReceiver_LoadSomethingElse, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithLegacyReceiver_LoadURL", MessageName::TestWithLegacyReceiver_LoadURL, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_OpaqueTypeSecurityAssertionReply", MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertionReply, ReceiverName::TestWithLegacyReceiver, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_PreferencesDidChange", MessageName::TestWithLegacyReceiver_PreferencesDidChange, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_RunJavaScriptAlertReply", MessageName::TestWithLegacyReceiver_RunJavaScriptAlertReply, ReceiverName::TestWithLegacyReceiver, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_SendDoubleAndFloat", MessageName::TestWithLegacyReceiver_SendDoubleAndFloat, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_SendInts", MessageName::TestWithLegacyReceiver_SendInts, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_SetVideoLayerID", MessageName::TestWithLegacyReceiver_SetVideoLayerID, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_TemplateTest", MessageName::TestWithLegacyReceiver_TemplateTest, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_TestParameterAttributes", MessageName::TestWithLegacyReceiver_TestParameterAttributes, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    Detail::MessageDescription { "TestWithLegacyReceiver_TouchEvent", MessageName::TestWithLegacyReceiver_TouchEvent, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithMultiLineExtendedAttributes_AlwaysEnabled", MessageName::TestWithMultiLineExtendedAttributes_AlwaysEnabled, ReceiverName::TestWithMultiLineExtendedAttributes, false, false, false, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithMultipleDispatchedFrom_AlwaysEnabled", MessageName::TestWithMultipleDispatchedFrom_AlwaysEnabled, ReceiverName::TestWithMultipleDispatchedFrom, false, false, false, ProcessName::Unknown, ProcessName::UI },
    Detail::MessageDescription { "TestWithSemaphore_ReceiveSemaphoreReply", MessageName::TestWithSemaphore_ReceiveSemaphoreReply, ReceiverName::TestWithSemaphore, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSemaphore_SendSemaphore", MessageName::TestWithSemaphore_SendSemaphore, ReceiverName::TestWithSemaphore, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSpanOfConst_TestSpanOfConstFloat", MessageName::TestWithSpanOfConst_TestSpanOfConstFloat, ReceiverName::TestWithSpanOfConst, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSpanOfConst_TestSpanOfConstFloatSegments", MessageName::TestWithSpanOfConst_TestSpanOfConstFloatSegments, ReceiverName::TestWithSpanOfConst, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStreamBatched_SendString", MessageName::TestWithStreamBatched_SendString, ReceiverName::TestWithStreamBatched, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStreamBuffer_SendStreamBuffer", MessageName::TestWithStreamBuffer_SendStreamBuffer, ReceiverName::TestWithStreamBuffer, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStreamServerConnectionHandle_SendStreamServerConnection", MessageName::TestWithStreamServerConnectionHandle_SendStreamServerConnection, ReceiverName::TestWithStreamServerConnectionHandle, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStreamSwiftEnabledBy_SendString", MessageName::TestWithStreamSwiftEnabledBy_SendString, ReceiverName::TestWithStreamSwiftEnabledBy, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStreamSwift_SendString", MessageName::TestWithStreamSwift_SendString, ReceiverName::TestWithStreamSwift, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStream_CallWithIdentifierReply", MessageName::TestWithStream_CallWithIdentifierReply, ReceiverName::TestWithStream, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(COCOA)
    Detail::MessageDescription { "TestWithStream_SendMachSendRight", MessageName::TestWithStream_SendMachSendRight, ReceiverName::TestWithStream, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithStream_SendString", MessageName::TestWithStream_SendString, ReceiverName::TestWithStream, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStream_SendStringAsyncReply", MessageName::TestWithStream_SendStringAsyncReply, ReceiverName::TestWithStream, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStringImpl_TestStringImpl", MessageName::TestWithStringImpl_TestStringImpl, ReceiverName::TestWithStringImpl, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStringImpl_TestStringImplWithReplyReply", MessageName::TestWithStringImpl_TestStringImplWithReplyReply, ReceiverName::TestWithStringImpl, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclassAndWantsAsyncDispatch_LoadURL", MessageName::TestWithSuperclassAndWantsAsyncDispatch_LoadURL, ReceiverName::TestWithSuperclassAndWantsAsyncDispatch, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclassAndWantsDispatch_LoadURL", MessageName::TestWithSuperclassAndWantsDispatch_LoadURL, ReceiverName::TestWithSuperclassAndWantsDispatch, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_LoadURL", MessageName::TestWithSuperclass_LoadURL, ReceiverName::TestWithSuperclass, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if ENABLE(TEST_FEATURE)
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageAnyThreadReply", MessageName::TestWithSuperclass_TestAsyncMessageAnyThreadReply, ReceiverName::TestWithSuperclass, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageReply", MessageName::TestWithSuperclass_TestAsyncMessageReply, ReceiverName::TestWithSuperclass, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageWithConnectionReply", MessageName::TestWithSuperclass_TestAsyncMessageWithConnectionReply, ReceiverName::TestWithSuperclass, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply", MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply, ReceiverName::TestWithSuperclass, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply", MessageName::TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply, ReceiverName::TestWithSuperclass, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithSuperclass_TestMessageWithMessageName", MessageName::TestWithSuperclass_TestMessageWithMessageName, ReceiverName::TestWithSuperclass, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply", MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply, ReceiverName::TestWithSwiftConditionallyAndEnabledBy, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftConditionally_TestAsyncMessageReply", MessageName::TestWithSwiftConditionally_TestAsyncMessageReply, ReceiverName::TestWithSwiftConditionally, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftIPCEnabledBy_GatedByEither", MessageName::TestWithSwiftIPCEnabledBy_GatedByEither, ReceiverName::TestWithSwiftIPCEnabledBy, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPCEnabledBy_GatedReply", MessageName::TestWithSwiftIPCEnabledBy_GatedReply, ReceiverName::TestWithSwiftIPCEnabledBy, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPCEnabledBy_Plain", MessageName::TestWithSwiftIPCEnabledBy_Plain, ReceiverName::TestWithSwiftIPCEnabledBy, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPCMessagesOnly_Notify", MessageName::TestWithSwiftIPCMessagesOnly_Notify, ReceiverName::TestWithSwiftIPCMessagesOnly, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPCMessagesOnly_QueryReply", MessageName::TestWithSwiftIPCMessagesOnly_QueryReply, ReceiverName::TestWithSwiftIPCMessagesOnly, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPCStream_Draw", MessageName::TestWithSwiftIPCStream_Draw, ReceiverName::TestWithSwiftIPCStream, true, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPCStream_FinishReply", MessageName::TestWithSwiftIPCStream_FinishReply, ReceiverName::TestWithSwiftIPCStream, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPCStream_SetLabel", MessageName::TestWithSwiftIPCStream_SetLabel, ReceiverName::TestWithSwiftIPCStream, true, false, false, ProcessName::WebContent, ProcessName::GPU },
#if ENABLE(TEST_CONDITION)
    Detail::MessageDescription { "TestWithSwiftIPC_Conditional", MessageName::TestWithSwiftIPC_Conditional, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithSwiftIPC_Gated", MessageName::TestWithSwiftIPC_Gated, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_Init", MessageName::TestWithSwiftIPC_Init, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_NoArguments", MessageName::TestWithSwiftIPC_NoArguments, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_OneArgument", MessageName::TestWithSwiftIPC_OneArgument, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply", MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply, ReceiverName::TestWithSwiftIPC, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPC_WithAsyncReplyReply", MessageName::TestWithSwiftIPC_WithAsyncReplyReply, ReceiverName::TestWithSwiftIPC, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPC_WithEmptyReplyReply", MessageName::TestWithSwiftIPC_WithEmptyReplyReply, ReceiverName::TestWithSwiftIPC, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPC_WithKeywordNamesReply", MessageName::TestWithSwiftIPC_WithKeywordNamesReply, ReceiverName::TestWithSwiftIPC, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPC_WithOptionalReply", MessageName::TestWithSwiftIPC_WithOptionalReply, ReceiverName::TestWithSwiftIPC, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPC_WithTwoRepliesReply", MessageName::TestWithSwiftIPC_WithTwoRepliesReply, ReceiverName::TestWithSwiftIPC, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftIPC_WithTypesReply", MessageName::TestWithSwiftIPC_WithTypesReply, ReceiverName::TestWithSwiftIPC, false, false, true, ProcessName::GPU, ProcessName::WebContent },
    Detail::MessageDescription { "TestWithSwiftTypesOptIn_CxxTypedMessageReply", MessageName::TestWithSwiftTypesOptIn_CxxTypedMessageReply, ReceiverName::TestWithSwiftTypesOptIn, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypesOptIn_SwiftTypedMessageReply", MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageReply, ReceiverName::TestWithSwiftTypesOptIn, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply", MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply, ReceiverName::TestWithSwiftTypesOptIn, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithCxxTypesReply", MessageName::TestWithSwiftTypes_MessageWithCxxTypesReply, ReceiverName::TestWithSwiftTypes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithEmptyReplyReply", MessageName::TestWithSwiftTypes_MessageWithEmptyReplyReply, ReceiverName::TestWithSwiftTypes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithMultipleRepliesReply", MessageName::TestWithSwiftTypes_MessageWithMultipleRepliesReply, ReceiverName::TestWithSwiftTypes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithRefsReply", MessageName::TestWithSwiftTypes_MessageWithRefsReply, ReceiverName::TestWithSwiftTypes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithReplyReply", MessageName::TestWithSwiftTypes_MessageWithReplyReply, ReceiverName::TestWithSwiftTypes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithoutParameters", MessageName::TestWithSwiftTypes_MessageWithoutParameters, ReceiverName::TestWithSwiftTypes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithoutReply", MessageName::TestWithSwiftTypes_MessageWithoutReply, ReceiverName::TestWithSwiftTypes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestAsyncMessageReply", MessageName::TestWithSwift_TestAsyncMessageReply, ReceiverName::TestWithSwift, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestMessageWithAliasedParameter", MessageName::TestWithSwift_TestMessageWithAliasedParameter, ReceiverName::TestWithSwift, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestMessageWithEmptyReplyReply", MessageName::TestWithSwift_TestMessageWithEmptyReplyReply, ReceiverName::TestWithSwift, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestThrowingMessageWithoutReply", MessageName::TestWithSwift_TestThrowingMessageWithoutReply, ReceiverName::TestWithSwift, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithValidator_AlwaysEnabled", MessageName::TestWithValidator_AlwaysEnabled, ReceiverName::TestWithValidator, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithValidator_EnabledIfPassValidation", MessageName::TestWithValidator_EnabledIfPassValidation, ReceiverName::TestWithValidator, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation", MessageName::TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation, ReceiverName::TestWithValidator, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithValidator_MessageWithReplyReply", MessageName::TestWithValidator_MessageWithReplyReply, ReceiverName::TestWithValidator, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithWantsAsyncDispatch_TestMessage", MessageName::TestWithWantsAsyncDispatch_TestMessage, ReceiverName::TestWithWantsAsyncDispatch, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithWantsDispatchNoSyncMessages_TestMessage", MessageName::TestWithWantsDispatchNoSyncMessages_TestMessage, ReceiverName::TestWithWantsDispatchNoSyncMessages, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithWantsDispatch_TestMessage", MessageName::TestWithWantsDispatch_TestMessage, ReceiverName::TestWithWantsDispatch, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    Detail::MessageDescription { "TestWithoutAttributes_AddEvent", MessageName::TestWithoutAttributes_AddEvent, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithoutAttributes_Close", MessageName::TestWithoutAttributes_Close, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_CreatePluginReply", MessageName::TestWithoutAttributes_CreatePluginReply, ReceiverName::TestWithoutAttributes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#if ENABLE(DEPRECATED_FEATURE)
    Detail::MessageDescription { "TestWithoutAttributes_DeprecatedOperation", MessageName::TestWithoutAttributes_DeprecatedOperation, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
#if PLATFORM(MAC)
    Detail::MessageDescription { "TestWithoutAttributes_DidCreateWebProcessConnection", MessageName::TestWithoutAttributes_DidCreateWebProcessConnection, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithoutAttributes_DidReceivePolicyDecision", MessageName::TestWithoutAttributes_DidReceivePolicyDecision, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if ENABLE(FEATURE_FOR_TESTING)
    Detail::MessageDescription { "TestWithoutAttributes_ExperimentalOperation", MessageName::TestWithoutAttributes_ExperimentalOperation, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithoutAttributes_GetPluginsReply", MessageName::TestWithoutAttributes_GetPluginsReply, ReceiverName::TestWithoutAttributes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(MAC)
    Detail::MessageDescription { "TestWithoutAttributes_InterpretKeyEventReply", MessageName::TestWithoutAttributes_InterpretKeyEventReply, ReceiverName::TestWithoutAttributes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
#if ENABLE(TOUCH_EVENTS)
    Detail::MessageDescription { "TestWithoutAttributes_LoadSomething", MessageName::TestWithoutAttributes_LoadSomething, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_LoadSomethingElse", MessageName::TestWithoutAttributes_LoadSomethingElse, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithoutAttributes_LoadURL", MessageName::TestWithoutAttributes_LoadURL, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_OpaqueTypeSecurityAssertionReply", MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertionReply, ReceiverName::TestWithoutAttributes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_PreferencesDidChange", MessageName::TestWithoutAttributes_PreferencesDidChange, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_RunJavaScriptAlertReply", MessageName::TestWithoutAttributes_RunJavaScriptAlertReply, ReceiverName::TestWithoutAttributes, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_SendDoubleAndFloat", MessageName::TestWithoutAttributes_SendDoubleAndFloat, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_SendInts", MessageName::TestWithoutAttributes_SendInts, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_SetVideoLayerID", MessageName::TestWithoutAttributes_SetVideoLayerID, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_TemplateTest", MessageName::TestWithoutAttributes_TemplateTest, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_TestParameterAttributes", MessageName::TestWithoutAttributes_TestParameterAttributes, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    Detail::MessageDescription { "TestWithoutAttributes_TouchEvent", MessageName::TestWithoutAttributes_TouchEvent, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithArgument", MessageName::TestWithoutUsingIPCConnection_MessageWithArgument, ReceiverName::TestWithoutUsingIPCConnection, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply", MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply, ReceiverName::TestWithoutUsingIPCConnection, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply", MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply, ReceiverName::TestWithoutUsingIPCConnection, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument", MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument, ReceiverName::TestWithoutUsingIPCConnection, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply", MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply, ReceiverName::TestWithoutUsingIPCConnection, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithoutArgument", MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgument, ReceiverName::TestWithoutUsingIPCConnection, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply", MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply, ReceiverName::TestWithoutUsingIPCConnection, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply", MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply, ReceiverName::TestWithoutUsingIPCConnection, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument", MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument, ReceiverName::TestWithoutUsingIPCConnection, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply", MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply, ReceiverName::TestWithoutUsingIPCConnection, false, false, true, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "CancelAsyncReply", MessageName::CancelAsyncReply, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "CancelSyncMessageReply", MessageName::CancelSyncMessageReply, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(COCOA)
    Detail::MessageDescription { "InitializeConnection", MessageName::InitializeConnection, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "InitializeStreamClientConnection", MessageName::InitializeStreamClientConnection, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "LegacySessionState", MessageName::LegacySessionState, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "ProcessOutOfStreamMessage", MessageName::ProcessOutOfStreamMessage, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "SetStreamDestinationID", MessageName::SetStreamDestinationID, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "SyncMessageReply", MessageName::SyncMessageReply, ReceiverName::IPC, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if USE(AVFOUNDATION)
    Detail::MessageDescription { "TestWithCVPixelBuffer_ReceiveCVPixelBuffer", MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBuffer, ReceiverName::TestWithCVPixelBuffer, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithImageData_ReceiveImageData", MessageName::TestWithImageData_ReceiveImageData, ReceiverName::TestWithImageData, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_CreatePlugin", MessageName::TestWithLegacyReceiver_CreatePlugin, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_GetPlugins", MessageName::TestWithLegacyReceiver_GetPlugins, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(MAC)
    Detail::MessageDescription { "TestWithLegacyReceiver_InterpretKeyEvent", MessageName::TestWithLegacyReceiver_InterpretKeyEvent, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithLegacyReceiver_OpaqueTypeSecurityAssertion", MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertion, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_RunJavaScriptAlert", MessageName::TestWithLegacyReceiver_RunJavaScriptAlert, ReceiverName::TestWithLegacyReceiver, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSemaphore_ReceiveSemaphore", MessageName::TestWithSemaphore_ReceiveSemaphore, ReceiverName::TestWithSemaphore, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStream_CallWithIdentifier", MessageName::TestWithStream_CallWithIdentifier, ReceiverName::TestWithStream, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStream_SendStringAsync", MessageName::TestWithStream_SendStringAsync, ReceiverName::TestWithStream, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStringImpl_TestStringImplWithReply", MessageName::TestWithStringImpl_TestStringImplWithReply, ReceiverName::TestWithStringImpl, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if ENABLE(TEST_FEATURE)
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessage", MessageName::TestWithSuperclass_TestAsyncMessage, ReceiverName::TestWithSuperclass, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageAnyThread", MessageName::TestWithSuperclass_TestAsyncMessageAnyThread, ReceiverName::TestWithSuperclass, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageWithConnection", MessageName::TestWithSuperclass_TestAsyncMessageWithConnection, ReceiverName::TestWithSuperclass, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageWithMultipleArguments", MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArguments, ReceiverName::TestWithSuperclass, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestAsyncMessageWithNoArguments", MessageName::TestWithSuperclass_TestAsyncMessageWithNoArguments, ReceiverName::TestWithSuperclass, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage", MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage, ReceiverName::TestWithSwiftConditionallyAndEnabledBy, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftConditionally_TestAsyncMessage", MessageName::TestWithSwiftConditionally_TestAsyncMessage, ReceiverName::TestWithSwiftConditionally, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftIPCEnabledBy_Gated", MessageName::TestWithSwiftIPCEnabledBy_Gated, ReceiverName::TestWithSwiftIPCEnabledBy, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPCMessagesOnly_Query", MessageName::TestWithSwiftIPCMessagesOnly_Query, ReceiverName::TestWithSwiftIPCMessagesOnly, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPCStream_Finish", MessageName::TestWithSwiftIPCStream_Finish, ReceiverName::TestWithSwiftIPCStream, true, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine", MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithAsyncReply", MessageName::TestWithSwiftIPC_WithAsyncReply, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithEmptyReply", MessageName::TestWithSwiftIPC_WithEmptyReply, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithKeywordNames", MessageName::TestWithSwiftIPC_WithKeywordNames, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithOptional", MessageName::TestWithSwiftIPC_WithOptional, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithTwoReplies", MessageName::TestWithSwiftIPC_WithTwoReplies, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_WithTypes", MessageName::TestWithSwiftIPC_WithTypes, ReceiverName::TestWithSwiftIPC, false, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftTypesOptIn_CxxTypedMessage", MessageName::TestWithSwiftTypesOptIn_CxxTypedMessage, ReceiverName::TestWithSwiftTypesOptIn, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypesOptIn_SwiftTypedMessage", MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessage, ReceiverName::TestWithSwiftTypesOptIn, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithCxxTypes", MessageName::TestWithSwiftTypes_MessageWithCxxTypes, ReceiverName::TestWithSwiftTypes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithEmptyReply", MessageName::TestWithSwiftTypes_MessageWithEmptyReply, ReceiverName::TestWithSwiftTypes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithMultipleReplies", MessageName::TestWithSwiftTypes_MessageWithMultipleReplies, ReceiverName::TestWithSwiftTypes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithRefs", MessageName::TestWithSwiftTypes_MessageWithRefs, ReceiverName::TestWithSwiftTypes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_MessageWithReply", MessageName::TestWithSwiftTypes_MessageWithReply, ReceiverName::TestWithSwiftTypes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestAsyncMessage", MessageName::TestWithSwift_TestAsyncMessage, ReceiverName::TestWithSwift, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestMessageWithEmptyReply", MessageName::TestWithSwift_TestMessageWithEmptyReply, ReceiverName::TestWithSwift, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithValidator_MessageWithReply", MessageName::TestWithValidator_MessageWithReply, ReceiverName::TestWithValidator, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_CreatePlugin", MessageName::TestWithoutAttributes_CreatePlugin, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_GetPlugins", MessageName::TestWithoutAttributes_GetPlugins, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(MAC)
    Detail::MessageDescription { "TestWithoutAttributes_InterpretKeyEvent", MessageName::TestWithoutAttributes_InterpretKeyEvent, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithoutAttributes_OpaqueTypeSecurityAssertion", MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertion, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_RunJavaScriptAlert", MessageName::TestWithoutAttributes_RunJavaScriptAlert, ReceiverName::TestWithoutAttributes, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_GetPluginProcessConnection", MessageName::TestWithLegacyReceiver_GetPluginProcessConnection, ReceiverName::TestWithLegacyReceiver, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithLegacyReceiver_TestMultipleAttributes", MessageName::TestWithLegacyReceiver_TestMultipleAttributes, ReceiverName::TestWithLegacyReceiver, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStreamSwift_SendStringSync", MessageName::TestWithStreamSwift_SendStringSync, ReceiverName::TestWithStreamSwift, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
#if PLATFORM(COCOA)
    Detail::MessageDescription { "TestWithStream_ReceiveMachSendRight", MessageName::TestWithStream_ReceiveMachSendRight, ReceiverName::TestWithStream, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithStream_SendAndReceiveMachSendRight", MessageName::TestWithStream_SendAndReceiveMachSendRight, ReceiverName::TestWithStream, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
#else
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown },
#endif
    Detail::MessageDescription { "TestWithStream_SendStringSync", MessageName::TestWithStream_SendStringSync, ReceiverName::TestWithStream, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage", MessageName::TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage, ReceiverName::TestWithSuperclassAndWantsAsyncDispatch, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclassAndWantsDispatch_TestSyncMessage", MessageName::TestWithSuperclassAndWantsDispatch_TestSyncMessage, ReceiverName::TestWithSuperclassAndWantsDispatch, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestSyncMessage", MessageName::TestWithSuperclass_TestSyncMessage, ReceiverName::TestWithSuperclass, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSuperclass_TestSynchronousMessage", MessageName::TestWithSuperclass_TestSynchronousMessage, ReceiverName::TestWithSuperclass, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage", MessageName::TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage, ReceiverName::TestWithSwiftConditionallyAndEnabledBy, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftConditionally_TestSyncMessage", MessageName::TestWithSwiftConditionally_TestSyncMessage, ReceiverName::TestWithSwiftConditionally, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftIPCStream_ReadBack", MessageName::TestWithSwiftIPCStream_ReadBack, ReceiverName::TestWithSwiftIPCStream, true, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPCStream_ReadBackOutOfStream", MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream, ReceiverName::TestWithSwiftIPCStream, true, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftIPC_SynchronousEcho", MessageName::TestWithSwiftIPC_SynchronousEcho, ReceiverName::TestWithSwiftIPC, true, false, false, ProcessName::WebContent, ProcessName::GPU },
    Detail::MessageDescription { "TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage", MessageName::TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage, ReceiverName::TestWithSwiftTypesOptIn, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage", MessageName::TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage, ReceiverName::TestWithSwiftTypesOptIn, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_SynchronousMessage", MessageName::TestWithSwiftTypes_SynchronousMessage, ReceiverName::TestWithSwiftTypes, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwiftTypes_SynchronousMessageWithoutParameters", MessageName::TestWithSwiftTypes_SynchronousMessageWithoutParameters, ReceiverName::TestWithSwiftTypes, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestSyncMessage", MessageName::TestWithSwift_TestSyncMessage, ReceiverName::TestWithSwift, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithSwift_TestThrowingMessageWithReply", MessageName::TestWithSwift_TestThrowingMessageWithReply, ReceiverName::TestWithSwift, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithWantsAsyncDispatch_TestSyncMessage", MessageName::TestWithWantsAsyncDispatch_TestSyncMessage, ReceiverName::TestWithWantsAsyncDispatch, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithWantsDispatch_TestSyncMessage", MessageName::TestWithWantsDispatch_TestSyncMessage, ReceiverName::TestWithWantsDispatch, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_GetPluginProcessConnection", MessageName::TestWithoutAttributes_GetPluginProcessConnection, ReceiverName::TestWithoutAttributes, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "TestWithoutAttributes_TestMultipleAttributes", MessageName::TestWithoutAttributes_TestMultipleAttributes, ReceiverName::TestWithoutAttributes, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "WrappedAsyncMessageForTesting", MessageName::WrappedAsyncMessageForTesting, ReceiverName::IPC, true, false, false, ProcessName::Unknown, ProcessName::Unknown },
    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid, false, false, false, ProcessName::Unknown, ProcessName::Unknown }
};

// A message that this build compiles out keeps its place, with an entry like the one for MessageName::Invalid.
static_assert([] {
    for (size_t i = 0; i < completeMessageDescriptions.size(); ++i) {
        auto& description = completeMessageDescriptions[i];
        if (description.name == MessageName::Invalid) {
            if (description.receiverName != ReceiverName::Invalid)
                return false;
        } else if (static_cast<size_t>(description.name) != i)
            return false;
    }
    return completeMessageDescriptions.back().name == MessageName::Invalid;
}());

static constexpr MessageTable completeTable { std::span { completeMessageDescriptions }, { } };

const MessageTable& completeMessageTable()
{
    return completeTable;
}

} // namespace IPC
