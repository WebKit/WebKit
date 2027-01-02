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

#include "JSIPCBinding.h"
#include "MessageArgumentDescriptions.h"
#include "MessageNames.h"

#if ENABLE(IPC_TESTING_API)

namespace IPC {

std::optional<JSC::JSValue> jsValueForArguments(JSC::JSGlobalObject* globalObject, MessageName name, Decoder& decoder)
{
    switch (name) {
#if USE(AVFOUNDATION)
    case MessageName::TestWithCVPixelBuffer_SendCVPixelBuffer:
        return jsValueForDecodedMessage<MessageName::TestWithCVPixelBuffer_SendCVPixelBuffer>(globalObject, decoder);
    case MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBuffer:
        return jsValueForDecodedMessage<MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBuffer>(globalObject, decoder);
    case MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBufferReply:
        return jsValueForDecodedMessage<MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBufferReply>(globalObject, decoder);
#endif
    case MessageName::TestWithDeferSendingOption_NoOptions:
        return jsValueForDecodedMessage<MessageName::TestWithDeferSendingOption_NoOptions>(globalObject, decoder);
    case MessageName::TestWithDeferSendingOption_NoIndices:
        return jsValueForDecodedMessage<MessageName::TestWithDeferSendingOption_NoIndices>(globalObject, decoder);
    case MessageName::TestWithDeferSendingOption_OneIndex:
        return jsValueForDecodedMessage<MessageName::TestWithDeferSendingOption_OneIndex>(globalObject, decoder);
    case MessageName::TestWithDeferSendingOption_MultipleIndices:
        return jsValueForDecodedMessage<MessageName::TestWithDeferSendingOption_MultipleIndices>(globalObject, decoder);
    case MessageName::TestWithDispatchedFromAndTo_AlwaysEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithDispatchedFromAndTo_AlwaysEnabled>(globalObject, decoder);
    case MessageName::TestWithDispatchedFromAndTo_UntrustedOrigin:
        return jsValueForDecodedMessage<MessageName::TestWithDispatchedFromAndTo_UntrustedOrigin>(globalObject, decoder);
    case MessageName::TestWithEnabledBy_AlwaysEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithEnabledBy_AlwaysEnabled>(globalObject, decoder);
    case MessageName::TestWithEnabledBy_ConditionallyEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithEnabledBy_ConditionallyEnabled>(globalObject, decoder);
    case MessageName::TestWithEnabledBy_ConditionallyEnabledAnd:
        return jsValueForDecodedMessage<MessageName::TestWithEnabledBy_ConditionallyEnabledAnd>(globalObject, decoder);
    case MessageName::TestWithEnabledBy_ConditionallyEnabledOr:
        return jsValueForDecodedMessage<MessageName::TestWithEnabledBy_ConditionallyEnabledOr>(globalObject, decoder);
    case MessageName::TestWithEnabledByAndConjunction_AlwaysEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithEnabledByAndConjunction_AlwaysEnabled>(globalObject, decoder);
    case MessageName::TestWithEnabledByOrConjunction_AlwaysEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithEnabledByOrConjunction_AlwaysEnabled>(globalObject, decoder);
#if PLATFORM(COCOA)
    case MessageName::TestWithIfMessage_LoadURL:
        return jsValueForDecodedMessage<MessageName::TestWithIfMessage_LoadURL>(globalObject, decoder);
#endif
#if PLATFORM(GTK)
    case MessageName::TestWithIfMessage_LoadURL:
        return jsValueForDecodedMessage<MessageName::TestWithIfMessage_LoadURL>(globalObject, decoder);
#endif
    case MessageName::TestWithImageData_SendImageData:
        return jsValueForDecodedMessage<MessageName::TestWithImageData_SendImageData>(globalObject, decoder);
    case MessageName::TestWithImageData_ReceiveImageData:
        return jsValueForDecodedMessage<MessageName::TestWithImageData_ReceiveImageData>(globalObject, decoder);
    case MessageName::TestWithImageData_SendBitmapOrText:
        return jsValueForDecodedMessage<MessageName::TestWithImageData_SendBitmapOrText>(globalObject, decoder);
    case MessageName::TestWithImageData_ReceiveImageDataReply:
        return jsValueForDecodedMessage<MessageName::TestWithImageData_ReceiveImageDataReply>(globalObject, decoder);
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithLegacyReceiver_LoadURL:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_LoadURL>(globalObject, decoder);
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithLegacyReceiver_LoadSomething:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_LoadSomething>(globalObject, decoder);
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithLegacyReceiver_TouchEvent:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_TouchEvent>(globalObject, decoder);
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithLegacyReceiver_AddEvent:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_AddEvent>(globalObject, decoder);
#endif
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithLegacyReceiver_LoadSomethingElse:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_LoadSomethingElse>(globalObject, decoder);
#endif
    case MessageName::TestWithLegacyReceiver_DidReceivePolicyDecision:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_DidReceivePolicyDecision>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_Close:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_Close>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_PreferencesDidChange:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_PreferencesDidChange>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_SendDoubleAndFloat:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_SendDoubleAndFloat>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_SendInts:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_SendInts>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_CreatePlugin:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_CreatePlugin>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_RunJavaScriptAlert:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_RunJavaScriptAlert>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_GetPlugins:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_GetPlugins>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_GetPluginProcessConnection:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_GetPluginProcessConnection>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_TestMultipleAttributes:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_TestMultipleAttributes>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_TestParameterAttributes:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_TestParameterAttributes>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_TemplateTest:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_TemplateTest>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_SetVideoLayerID:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_SetVideoLayerID>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertion:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertion>(globalObject, decoder);
#if PLATFORM(MAC)
    case MessageName::TestWithLegacyReceiver_DidCreateWebProcessConnection:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_DidCreateWebProcessConnection>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_InterpretKeyEvent:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_InterpretKeyEvent>(globalObject, decoder);
#endif
#if ENABLE(DEPRECATED_FEATURE)
    case MessageName::TestWithLegacyReceiver_DeprecatedOperation:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_DeprecatedOperation>(globalObject, decoder);
#endif
#if ENABLE(FEATURE_FOR_TESTING)
    case MessageName::TestWithLegacyReceiver_ExperimentalOperation:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_ExperimentalOperation>(globalObject, decoder);
#endif
    case MessageName::TestWithLegacyReceiver_CreatePluginReply:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_CreatePluginReply>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_RunJavaScriptAlertReply:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_RunJavaScriptAlertReply>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_GetPluginsReply:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_GetPluginsReply>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertionReply:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertionReply>(globalObject, decoder);
#if PLATFORM(MAC)
    case MessageName::TestWithLegacyReceiver_InterpretKeyEventReply:
        return jsValueForDecodedMessage<MessageName::TestWithLegacyReceiver_InterpretKeyEventReply>(globalObject, decoder);
#endif
#endif
    case MessageName::TestWithMultiLineExtendedAttributes_AlwaysEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithMultiLineExtendedAttributes_AlwaysEnabled>(globalObject, decoder);
    case MessageName::TestWithMultipleDispatchedFrom_AlwaysEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithMultipleDispatchedFrom_AlwaysEnabled>(globalObject, decoder);
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithoutAttributes_LoadURL:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_LoadURL>(globalObject, decoder);
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithoutAttributes_LoadSomething:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_LoadSomething>(globalObject, decoder);
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithoutAttributes_TouchEvent:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_TouchEvent>(globalObject, decoder);
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithoutAttributes_AddEvent:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_AddEvent>(globalObject, decoder);
#endif
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithoutAttributes_LoadSomethingElse:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_LoadSomethingElse>(globalObject, decoder);
#endif
    case MessageName::TestWithoutAttributes_DidReceivePolicyDecision:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_DidReceivePolicyDecision>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_Close:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_Close>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_PreferencesDidChange:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_PreferencesDidChange>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_SendDoubleAndFloat:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_SendDoubleAndFloat>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_SendInts:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_SendInts>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_CreatePlugin:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_CreatePlugin>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_RunJavaScriptAlert:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_RunJavaScriptAlert>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_GetPlugins:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_GetPlugins>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_GetPluginProcessConnection:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_GetPluginProcessConnection>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_TestMultipleAttributes:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_TestMultipleAttributes>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_TestParameterAttributes:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_TestParameterAttributes>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_TemplateTest:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_TemplateTest>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_SetVideoLayerID:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_SetVideoLayerID>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertion:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertion>(globalObject, decoder);
#if PLATFORM(MAC)
    case MessageName::TestWithoutAttributes_DidCreateWebProcessConnection:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_DidCreateWebProcessConnection>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_InterpretKeyEvent:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_InterpretKeyEvent>(globalObject, decoder);
#endif
#if ENABLE(DEPRECATED_FEATURE)
    case MessageName::TestWithoutAttributes_DeprecatedOperation:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_DeprecatedOperation>(globalObject, decoder);
#endif
#if ENABLE(FEATURE_FOR_TESTING)
    case MessageName::TestWithoutAttributes_ExperimentalOperation:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_ExperimentalOperation>(globalObject, decoder);
#endif
    case MessageName::TestWithoutAttributes_CreatePluginReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_CreatePluginReply>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_RunJavaScriptAlertReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_RunJavaScriptAlertReply>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_GetPluginsReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_GetPluginsReply>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertionReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertionReply>(globalObject, decoder);
#if PLATFORM(MAC)
    case MessageName::TestWithoutAttributes_InterpretKeyEventReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutAttributes_InterpretKeyEventReply>(globalObject, decoder);
#endif
#endif
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgument:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgument>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgument:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithArgument>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply:
        return jsValueForDecodedMessage<MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply>(globalObject, decoder);
    case MessageName::TestWithSemaphore_SendSemaphore:
        return jsValueForDecodedMessage<MessageName::TestWithSemaphore_SendSemaphore>(globalObject, decoder);
    case MessageName::TestWithSemaphore_ReceiveSemaphore:
        return jsValueForDecodedMessage<MessageName::TestWithSemaphore_ReceiveSemaphore>(globalObject, decoder);
    case MessageName::TestWithSemaphore_ReceiveSemaphoreReply:
        return jsValueForDecodedMessage<MessageName::TestWithSemaphore_ReceiveSemaphoreReply>(globalObject, decoder);
    case MessageName::TestWithSpanOfConst_TestSpanOfConstFloat:
        return jsValueForDecodedMessage<MessageName::TestWithSpanOfConst_TestSpanOfConstFloat>(globalObject, decoder);
    case MessageName::TestWithSpanOfConst_TestSpanOfConstFloatSegments:
        return jsValueForDecodedMessage<MessageName::TestWithSpanOfConst_TestSpanOfConstFloatSegments>(globalObject, decoder);
    case MessageName::TestWithStream_SendString:
        return jsValueForDecodedMessage<MessageName::TestWithStream_SendString>(globalObject, decoder);
    case MessageName::TestWithStream_SendStringAsync:
        return jsValueForDecodedMessage<MessageName::TestWithStream_SendStringAsync>(globalObject, decoder);
    case MessageName::TestWithStream_SendStringSync:
        return jsValueForDecodedMessage<MessageName::TestWithStream_SendStringSync>(globalObject, decoder);
    case MessageName::TestWithStream_CallWithIdentifier:
        return jsValueForDecodedMessage<MessageName::TestWithStream_CallWithIdentifier>(globalObject, decoder);
#if PLATFORM(COCOA)
    case MessageName::TestWithStream_SendMachSendRight:
        return jsValueForDecodedMessage<MessageName::TestWithStream_SendMachSendRight>(globalObject, decoder);
    case MessageName::TestWithStream_ReceiveMachSendRight:
        return jsValueForDecodedMessage<MessageName::TestWithStream_ReceiveMachSendRight>(globalObject, decoder);
    case MessageName::TestWithStream_SendAndReceiveMachSendRight:
        return jsValueForDecodedMessage<MessageName::TestWithStream_SendAndReceiveMachSendRight>(globalObject, decoder);
#endif
    case MessageName::TestWithStream_SendStringAsyncReply:
        return jsValueForDecodedMessage<MessageName::TestWithStream_SendStringAsyncReply>(globalObject, decoder);
    case MessageName::TestWithStream_CallWithIdentifierReply:
        return jsValueForDecodedMessage<MessageName::TestWithStream_CallWithIdentifierReply>(globalObject, decoder);
    case MessageName::TestWithStreamBatched_SendString:
        return jsValueForDecodedMessage<MessageName::TestWithStreamBatched_SendString>(globalObject, decoder);
    case MessageName::TestWithStreamBuffer_SendStreamBuffer:
        return jsValueForDecodedMessage<MessageName::TestWithStreamBuffer_SendStreamBuffer>(globalObject, decoder);
    case MessageName::TestWithStreamServerConnectionHandle_SendStreamServerConnection:
        return jsValueForDecodedMessage<MessageName::TestWithStreamServerConnectionHandle_SendStreamServerConnection>(globalObject, decoder);
    case MessageName::TestWithStreamSwift_SendString:
        return jsValueForDecodedMessage<MessageName::TestWithStreamSwift_SendString>(globalObject, decoder);
    case MessageName::TestWithStreamSwift_SendStringSync:
        return jsValueForDecodedMessage<MessageName::TestWithStreamSwift_SendStringSync>(globalObject, decoder);
    case MessageName::TestWithStreamSwiftEnabledBy_SendString:
        return jsValueForDecodedMessage<MessageName::TestWithStreamSwiftEnabledBy_SendString>(globalObject, decoder);
    case MessageName::TestWithStringImpl_TestStringImpl:
        return jsValueForDecodedMessage<MessageName::TestWithStringImpl_TestStringImpl>(globalObject, decoder);
    case MessageName::TestWithStringImpl_TestStringImplWithReply:
        return jsValueForDecodedMessage<MessageName::TestWithStringImpl_TestStringImplWithReply>(globalObject, decoder);
    case MessageName::TestWithStringImpl_TestStringImplWithReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithStringImpl_TestStringImplWithReplyReply>(globalObject, decoder);
    case MessageName::TestWithSuperclass_LoadURL:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_LoadURL>(globalObject, decoder);
#if ENABLE(TEST_FEATURE)
    case MessageName::TestWithSuperclass_TestAsyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageAnyThread:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageAnyThread>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithNoArguments:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageWithNoArguments>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArguments:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArguments>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithConnection:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageWithConnection>(globalObject, decoder);
#endif
    case MessageName::TestWithSuperclass_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestSynchronousMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestSynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestMessageWithMessageName:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestMessageWithMessageName>(globalObject, decoder);
#if ENABLE(TEST_FEATURE)
    case MessageName::TestWithSuperclass_TestAsyncMessageReply:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageReply>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageAnyThreadReply:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageAnyThreadReply>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithConnectionReply:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclass_TestAsyncMessageWithConnectionReply>(globalObject, decoder);
#endif
    case MessageName::TestWithSuperclassAndWantsAsyncDispatch_LoadURL:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclassAndWantsAsyncDispatch_LoadURL>(globalObject, decoder);
    case MessageName::TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclassAndWantsDispatch_LoadURL:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclassAndWantsDispatch_LoadURL>(globalObject, decoder);
    case MessageName::TestWithSuperclassAndWantsDispatch_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSuperclassAndWantsDispatch_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwift_TestAsyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwift_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwift_TestMessageWithAliasedParameter:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestMessageWithAliasedParameter>(globalObject, decoder);
    case MessageName::TestWithSwift_TestThrowingMessageWithReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestThrowingMessageWithReply>(globalObject, decoder);
    case MessageName::TestWithSwift_TestThrowingMessageWithoutReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestThrowingMessageWithoutReply>(globalObject, decoder);
    case MessageName::TestWithSwift_TestMessageWithEmptyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestMessageWithEmptyReply>(globalObject, decoder);
    case MessageName::TestWithSwift_TestAsyncMessageReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestAsyncMessageReply>(globalObject, decoder);
    case MessageName::TestWithSwift_TestMessageWithEmptyReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwift_TestMessageWithEmptyReplyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionally_TestAsyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftConditionally_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionally_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftConditionally_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionally_TestAsyncMessageReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftConditionally_TestAsyncMessageReply>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_NoArguments:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_NoArguments>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_OneArgument:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_OneArgument>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithAsyncReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithAsyncReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithTwoReplies:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTwoReplies>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithOptional:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithOptional>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithEmptyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithEmptyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithTypes:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTypes>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithKeywordNames:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithKeywordNames>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_Init:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_Init>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_SynchronousEcho:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_SynchronousEcho>(globalObject, decoder);
#if ENABLE(TEST_CONDITION)
    case MessageName::TestWithSwiftIPC_Conditional:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_Conditional>(globalObject, decoder);
#endif
    case MessageName::TestWithSwiftIPC_Gated:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_Gated>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithAsyncReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithAsyncReplyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithTwoRepliesReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTwoRepliesReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithOptionalReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithOptionalReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithEmptyReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithEmptyReplyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithTypesReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithTypesReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithKeywordNamesReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithKeywordNamesReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCEnabledBy_Plain:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_Plain>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCEnabledBy_Gated:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_Gated>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCEnabledBy_GatedByEither:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_GatedByEither>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCEnabledBy_GatedReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCEnabledBy_GatedReply>(globalObject, decoder);
#if ENABLE(TEST_CONDITION)
    case MessageName::TestWithSwiftIPCMessagesOnly_Notify:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCMessagesOnly_Notify>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCMessagesOnly_Query:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCMessagesOnly_Query>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCMessagesOnly_QueryReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCMessagesOnly_QueryReply>(globalObject, decoder);
#endif
    case MessageName::TestWithSwiftIPCStream_Draw:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_Draw>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCStream_ReadBack:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_ReadBack>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCStream_Finish:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_Finish>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCStream_SetLabel:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_SetLabel>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCStream_FinishReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftIPCStream_FinishReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithoutReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithoutReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithoutParameters:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithoutParameters>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithMultipleReplies:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithMultipleReplies>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithEmptyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithEmptyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithRefs:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithRefs>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_SynchronousMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_SynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_SynchronousMessageWithoutParameters:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_SynchronousMessageWithoutParameters>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithCxxTypes:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithCxxTypes>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithReplyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithMultipleRepliesReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithMultipleRepliesReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithEmptyReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithEmptyReplyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithRefsReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithRefsReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithCxxTypesReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypes_MessageWithCxxTypesReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypesOptIn_CxxTypedMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedMessageReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypesOptIn_CxxTypedMessageReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageReply:
        return jsValueForDecodedMessage<MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageReply>(globalObject, decoder);
    case MessageName::TestWithValidator_AlwaysEnabled:
        return jsValueForDecodedMessage<MessageName::TestWithValidator_AlwaysEnabled>(globalObject, decoder);
    case MessageName::TestWithValidator_EnabledIfPassValidation:
        return jsValueForDecodedMessage<MessageName::TestWithValidator_EnabledIfPassValidation>(globalObject, decoder);
    case MessageName::TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation:
        return jsValueForDecodedMessage<MessageName::TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation>(globalObject, decoder);
    case MessageName::TestWithValidator_MessageWithReply:
        return jsValueForDecodedMessage<MessageName::TestWithValidator_MessageWithReply>(globalObject, decoder);
    case MessageName::TestWithValidator_MessageWithReplyReply:
        return jsValueForDecodedMessage<MessageName::TestWithValidator_MessageWithReplyReply>(globalObject, decoder);
    case MessageName::TestWithWantsAsyncDispatch_TestMessage:
        return jsValueForDecodedMessage<MessageName::TestWithWantsAsyncDispatch_TestMessage>(globalObject, decoder);
    case MessageName::TestWithWantsAsyncDispatch_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithWantsAsyncDispatch_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithWantsDispatch_TestMessage:
        return jsValueForDecodedMessage<MessageName::TestWithWantsDispatch_TestMessage>(globalObject, decoder);
    case MessageName::TestWithWantsDispatch_TestSyncMessage:
        return jsValueForDecodedMessage<MessageName::TestWithWantsDispatch_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithWantsDispatchNoSyncMessages_TestMessage:
        return jsValueForDecodedMessage<MessageName::TestWithWantsDispatchNoSyncMessages_TestMessage>(globalObject, decoder);
    default:
        break;
    }
    return std::nullopt;
}

std::optional<JSC::JSValue> jsValueForReplyArguments(JSC::JSGlobalObject* globalObject, MessageName name, Decoder& decoder)
{
    switch (name) {
#if USE(AVFOUNDATION)
    case MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBuffer:
        return jsValueForDecodedMessageReply<MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBuffer>(globalObject, decoder);
#endif
    case MessageName::TestWithImageData_ReceiveImageData:
        return jsValueForDecodedMessageReply<MessageName::TestWithImageData_ReceiveImageData>(globalObject, decoder);
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithLegacyReceiver_CreatePlugin:
        return jsValueForDecodedMessageReply<MessageName::TestWithLegacyReceiver_CreatePlugin>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_RunJavaScriptAlert:
        return jsValueForDecodedMessageReply<MessageName::TestWithLegacyReceiver_RunJavaScriptAlert>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_GetPlugins:
        return jsValueForDecodedMessageReply<MessageName::TestWithLegacyReceiver_GetPlugins>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_GetPluginProcessConnection:
        return jsValueForDecodedMessageReply<MessageName::TestWithLegacyReceiver_GetPluginProcessConnection>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_TestMultipleAttributes:
        return jsValueForDecodedMessageReply<MessageName::TestWithLegacyReceiver_TestMultipleAttributes>(globalObject, decoder);
    case MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertion:
        return jsValueForDecodedMessageReply<MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertion>(globalObject, decoder);
#if PLATFORM(MAC)
    case MessageName::TestWithLegacyReceiver_InterpretKeyEvent:
        return jsValueForDecodedMessageReply<MessageName::TestWithLegacyReceiver_InterpretKeyEvent>(globalObject, decoder);
#endif
#endif
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithoutAttributes_CreatePlugin:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutAttributes_CreatePlugin>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_RunJavaScriptAlert:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutAttributes_RunJavaScriptAlert>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_GetPlugins:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutAttributes_GetPlugins>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_GetPluginProcessConnection:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutAttributes_GetPluginProcessConnection>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_TestMultipleAttributes:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutAttributes_TestMultipleAttributes>(globalObject, decoder);
    case MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertion:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertion>(globalObject, decoder);
#if PLATFORM(MAC)
    case MessageName::TestWithoutAttributes_InterpretKeyEvent:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutAttributes_InterpretKeyEvent>(globalObject, decoder);
#endif
#endif
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply>(globalObject, decoder);
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument:
        return jsValueForDecodedMessageReply<MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument>(globalObject, decoder);
    case MessageName::TestWithSemaphore_ReceiveSemaphore:
        return jsValueForDecodedMessageReply<MessageName::TestWithSemaphore_ReceiveSemaphore>(globalObject, decoder);
    case MessageName::TestWithStream_SendStringAsync:
        return jsValueForDecodedMessageReply<MessageName::TestWithStream_SendStringAsync>(globalObject, decoder);
    case MessageName::TestWithStream_SendStringSync:
        return jsValueForDecodedMessageReply<MessageName::TestWithStream_SendStringSync>(globalObject, decoder);
    case MessageName::TestWithStream_CallWithIdentifier:
        return jsValueForDecodedMessageReply<MessageName::TestWithStream_CallWithIdentifier>(globalObject, decoder);
#if PLATFORM(COCOA)
    case MessageName::TestWithStream_ReceiveMachSendRight:
        return jsValueForDecodedMessageReply<MessageName::TestWithStream_ReceiveMachSendRight>(globalObject, decoder);
    case MessageName::TestWithStream_SendAndReceiveMachSendRight:
        return jsValueForDecodedMessageReply<MessageName::TestWithStream_SendAndReceiveMachSendRight>(globalObject, decoder);
#endif
    case MessageName::TestWithStreamSwift_SendStringSync:
        return jsValueForDecodedMessageReply<MessageName::TestWithStreamSwift_SendStringSync>(globalObject, decoder);
    case MessageName::TestWithStringImpl_TestStringImplWithReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithStringImpl_TestStringImplWithReply>(globalObject, decoder);
#if ENABLE(TEST_FEATURE)
    case MessageName::TestWithSuperclass_TestAsyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclass_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageAnyThread:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclass_TestAsyncMessageAnyThread>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithNoArguments:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclass_TestAsyncMessageWithNoArguments>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArguments:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArguments>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestAsyncMessageWithConnection:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclass_TestAsyncMessageWithConnection>(globalObject, decoder);
#endif
    case MessageName::TestWithSuperclass_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclass_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclass_TestSynchronousMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclass_TestSynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSuperclassAndWantsDispatch_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSuperclassAndWantsDispatch_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwift_TestAsyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwift_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwift_TestThrowingMessageWithReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestThrowingMessageWithReply>(globalObject, decoder);
    case MessageName::TestWithSwift_TestMessageWithEmptyReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwift_TestMessageWithEmptyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionally_TestAsyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftConditionally_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionally_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftConditionally_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithAsyncReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithAsyncReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithTwoReplies:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithTwoReplies>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithOptional:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithOptional>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithEmptyReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithEmptyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithTypes:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithTypes>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithKeywordNames:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithKeywordNames>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine>(globalObject, decoder);
    case MessageName::TestWithSwiftIPC_SynchronousEcho:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPC_SynchronousEcho>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCEnabledBy_Gated:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCEnabledBy_Gated>(globalObject, decoder);
#if ENABLE(TEST_CONDITION)
    case MessageName::TestWithSwiftIPCMessagesOnly_Query:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCMessagesOnly_Query>(globalObject, decoder);
#endif
    case MessageName::TestWithSwiftIPCStream_ReadBack:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCStream_ReadBack>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream>(globalObject, decoder);
    case MessageName::TestWithSwiftIPCStream_Finish:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftIPCStream_Finish>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypes_MessageWithReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithMultipleReplies:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypes_MessageWithMultipleReplies>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithEmptyReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypes_MessageWithEmptyReply>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithRefs:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypes_MessageWithRefs>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_SynchronousMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypes_SynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_SynchronousMessageWithoutParameters:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypes_SynchronousMessageWithoutParameters>(globalObject, decoder);
    case MessageName::TestWithSwiftTypes_MessageWithCxxTypes:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypes_MessageWithCxxTypes>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypesOptIn_CxxTypedMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage>(globalObject, decoder);
    case MessageName::TestWithValidator_MessageWithReply:
        return jsValueForDecodedMessageReply<MessageName::TestWithValidator_MessageWithReply>(globalObject, decoder);
    case MessageName::TestWithWantsAsyncDispatch_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithWantsAsyncDispatch_TestSyncMessage>(globalObject, decoder);
    case MessageName::TestWithWantsDispatch_TestSyncMessage:
        return jsValueForDecodedMessageReply<MessageName::TestWithWantsDispatch_TestSyncMessage>(globalObject, decoder);
    default:
        break;
    }
    return std::nullopt;
}

Vector<ASCIILiteral> serializedIdentifiers()
{
    return {
        "IPC::AsyncReplyID"_s,
        "WebCore::AgentClusterIdentifier"_s,
        "WebCore::AttributedStringTextListID"_s,
        "WebCore::AttributedStringTextTableBlockID"_s,
        "WebCore::AttributedStringTextTableID"_s,
        "WebCore::BackForwardFrameItemIdentifierID"_s,
        "WebCore::BackForwardItemIdentifierID"_s,
        "WebCore::BackgroundFetchRecordIdentifier"_s,
        "WebCore::BrowsingContextGroupIdentifier"_s,
        "WebCore::DOMCacheIdentifierID"_s,
        "WebCore::DebuggerPauseSessionIdentifier"_s,
        "WebCore::DictationContext"_s,
        "WebCore::NodeIdentifier"_s,
        "WebCore::DeferredFetchIdentifier"_s,
        "WebCore::FetchIdentifier"_s,
        "WebCore::FileSystemHandleIdentifier"_s,
        "WebCore::FileSystemSyncAccessHandleIdentifier"_s,
        "WebCore::FileSystemWritableFileStreamIdentifier"_s,
        "WebCore::FrameIdentifier"_s,
        "WebCore::IDBIndexIdentifier"_s,
        "WebCore::IDBObjectStoreIdentifier"_s,
        "WebCore::ImageDecoderIdentifier"_s,
        "WebCore::InbandGenericCueIdentifier"_s,
        "WebCore::LayerHostingContextIdentifier"_s,
        "WebCore::LibWebRTCSocketIdentifier"_s,
        "WebCore::MediaKeySystemRequestIdentifier"_s,
        "WebCore::MediaPlayerClientIdentifier"_s,
        "WebCore::MediaPlayerIdentifier"_s,
        "WebCore::MediaSessionGroupIdentifier"_s,
        "WebCore::MediaSessionIdentifier"_s,
        "WebCore::ModelPlayerIdentifier"_s,
        "WebCore::MediaUniqueIdentifier"_s,
        "WebCore::NavigationIdentifierID"_s,
        "WebCore::OpaqueOriginIdentifier"_s,
        "WebCore::PendingNavigateEventIdentifier"_s,
        "WebCore::PageIdentifier"_s,
        "WebCore::PlaceholderFrameIdentifier"_s,
        "WebCore::PlatformLayerIdentifierID"_s,
        "WebCore::PlaybackTargetClientContextID"_s,
        "WebCore::NonSerializedDataIdentifier"_s,
        "WebCore::PendingStreamIdentifier"_s,
        "WebCore::PortIdentifier"_s,
        "WebCore::ProcessIdentifier"_s,
        "WebCore::PushSubscriptionIdentifier"_s,
        "WebCore::RTCDataChannelLocalIdentifier"_s,
        "WebCore::RealtimeMediaSourceIdentifier"_s,
        "WebCore::RenderingResourceIdentifier"_s,
        "WebCore::ResourceLoaderIdentifier"_s,
        "WebCore::SWServerConnectionIdentifier"_s,
        "WebCore::SamplesRendererTrackIdentifier"_s,
        "WebCore::ScrollingNodeIdentifier"_s,
        "WebCore::ScrollRequestIdentifier"_s,
        "WebCore::ServiceWorkerIdentifier"_s,
        "WebCore::ServiceWorkerJobIdentifier"_s,
        "WebCore::ServiceWorkerRegistrationIdentifier"_s,
        "WebCore::SharedWorkerIdentifier"_s,
        "WebCore::SharedWorkerObjectIdentifierID"_s,
        "WebCore::SleepDisablerIdentifier"_s,
        "WebCore::SpeechRecognitionConnectionClientIdentifier"_s,
        "WebCore::TextCheckingRequestIdentifier"_s,
        "WebCore::TextManipulationItemIdentifier"_s,
        "WebCore::TextManipulationTokenIdentifier"_s,
        "WebCore::TimelineIdentifier"_s,
        "WebCore::IDBDatabaseConnectionIdentifier"_s,
        "WebCore::IDBResourceObjectIdentifier"_s,
        "WebCore::UserGestureTokenIdentifierID"_s,
        "WebCore::UserMediaRequestIdentifier"_s,
        "WebCore::WebLockIdentifierID"_s,
        "WebCore::WebProcessJSHandleIdentifier"_s,
        "WebCore::WebSocketIdentifier"_s,
        "WebCore::WebTransportSendGroupIdentifier"_s,
        "WebCore::WebTransportStreamIdentifier"_s,
        "WebCore::WindowIdentifier"_s,
        "WebCore::XRHitTestSourceIdentifier"_s,
        "WebKit::AudioMediaStreamTrackRendererInternalUnitIdentifier"_s,
        "WebKit::AuthenticationChallengeIdentifier"_s,
        "WebKit::ContextMenuForDragRequestIdentifier"_s,
        "WebKit::WebModelIdentifier"_s,
        "WebKit::DataTaskIdentifier"_s,
        "WebKit::DisplayLinkObserverID"_s,
        "WebKit::DownloadID"_s,
        "WebKit::DrawingAreaIdentifier"_s,
        "WebKit::GeolocationIdentifier"_s,
        "WebKit::GPUProcessConnectionIdentifier"_s,
        "WebKit::ImageBufferSetIdentifier"_s,
        "WebKit::RemoteGraphicsContextGLIdentifier"_s,
        "WebKit::IPCConnectionTesterIdentifier"_s,
        "WebKit::IPCStreamTesterIdentifier"_s,
        "WebKit::JSObjectID"_s,
        "WebKit::LegacyCustomProtocolID"_s,
        "WebKit::LibWebRTCResolverIdentifier"_s,
        "WebKit::LogStreamIdentifier"_s,
        "WebKit::MarkSurfacesAsVolatileRequestIdentifier"_s,
        "WebKit::MessageBatchIdentifier"_s,
        "WebKit::NetworkResourceLoadIdentifier"_s,
        "WebKit::NonProcessQualifiedContentWorldIdentifier"_s,
        "WebKit::NonProcessQualifiedRealmIdentifier"_s,
        "WebKit::PDFPluginIdentifier"_s,
        "WebKit::PageGroupIdentifier"_s,
        "WebKit::PolicyListenerIdentifier"_s,
        "WebKit::QuotaIncreaseRequestIdentifier"_s,
        "WebKit::RemoteAudioDestinationIdentifier"_s,
        "WebKit::RemoteAudioHardwareListenerIdentifier"_s,
        "WebKit::RemoteAudioVideoRendererIdentifier"_s,
        "WebKit::RemoteCDMIdentifier"_s,
        "WebKit::RemoteCDMInstanceIdentifier"_s,
        "WebKit::RemoteCDMInstanceSessionIdentifier"_s,
        "WebKit::RemoteGraphicsContextIdentifier"_s,
        "WebKit::RemoteGPUIdentifier"_s,
        "WebKit::RemoteGradientIdentifier"_s,
        "WebKit::RemoteFreeformGradientIdentifier"_s,
        "WebKit::RemoteMeshGradientIdentifier"_s,
        "WebKit::RemoteDisplayListIdentifier"_s,
        "WebKit::RemoteDisplayListRecorderIdentifier"_s,
        "WebKit::RemoteLegacyCDMIdentifier"_s,
        "WebKit::RemoteLegacyCDMSessionIdentifier"_s,
        "WebKit::RemoteMediaResourceIdentifier"_s,
        "WebKit::RemoteMediaResourceLoaderIdentifier"_s,
        "WebKit::RemotePathImplIdentifier"_s,
        "WebKit::RemoteRemoteCommandListenerIdentifier"_s,
        "WebKit::RemoteSerializedImageBufferIdentifier"_s,
        "WebKit::RemoteSnapshotRecorderIdentifier"_s,
        "WebKit::RemoteVideoFrameIdentifier"_s,
        "WebKit::RemoteRenderingBackendIdentifier"_s,
        "WebKit::RendererBufferIdentifier"_s,
        "WebKit::RenderingUpdateID"_s,
        "WebKit::RetrieveRecordResponseBodyCallbackIdentifier"_s,
        "WebKit::SampleBufferDisplayLayerIdentifier"_s,
        "WebKit::ScriptMessageHandlerIdentifier"_s,
        "WebKit::ShapeDetectionIdentifier"_s,
        "WebKit::StorageAreaIdentifier"_s,
        "WebKit::StorageAreaImplIdentifier"_s,
        "WebKit::StorageAreaMapIdentifier"_s,
        "WebKit::StorageNamespaceIdentifier"_s,
        "WebKit::TabCaptureWindowConsumerIdentifier"_s,
        "WebKit::TabCaptureWindowIdentifier"_s,
        "WebKit::TapIdentifier"_s,
        "WebKit::TextCheckerRequestID"_s,
        "WebKit::UserContentControllerIdentifier"_s,
        "WebKit::UserScriptIdentifier"_s,
        "WebKit::UserStyleSheetIdentifier"_s,
        "WebKit::VideoDecoderIdentifier"_s,
        "WebKit::VideoEncoderIdentifier"_s,
        "WebKit::VisitedLinkTableIdentifier"_s,
        "WebKit::WebExtensionContextIdentifier"_s,
        "WebKit::WebExtensionControllerIdentifier"_s,
        "WebKit::WebExtensionFrameIdentifier"_s,
        "WebKit::WebExtensionPortChannelIdentifier"_s,
        "WebKit::WebExtensionTabIdentifier"_s,
        "WebKit::WebExtensionWindowIdentifier"_s,
        "WebKit::WebGPUAdapterIdentifier"_s,
        "WebKit::WebGPUBindGroupIdentifier"_s,
        "WebKit::WebGPUBindGroupLayoutIdentifier"_s,
        "WebKit::WebGPUBufferIdentifier"_s,
        "WebKit::WebGPUCommandBufferIdentifier"_s,
        "WebKit::WebGPUCommandEncoderIdentifier"_s,
        "WebKit::WebGPUCompositorIntegrationIdentifier"_s,
        "WebKit::WebGPUComputePassEncoderIdentifier"_s,
        "WebKit::WebGPUComputePipelineIdentifier"_s,
        "WebKit::WebGPUDeviceIdentifier"_s,
        "WebKit::WebGPUExternalTextureIdentifier"_s,
        "WebKit::WebGPUIdentifier"_s,
        "WebKit::WebGPUPipelineLayoutIdentifier"_s,
        "WebKit::WebGPUPresentationContextIdentifier"_s,
        "WebKit::WebGPUQuerySetIdentifier"_s,
        "WebKit::WebGPUQueueIdentifier"_s,
        "WebKit::WebGPURenderBundleEncoderIdentifier"_s,
        "WebKit::WebGPURenderBundleIdentifier"_s,
        "WebKit::WebGPURenderPassEncoderIdentifier"_s,
        "WebKit::WebGPURenderPipelineIdentifier"_s,
        "WebKit::WebGPUSamplerIdentifier"_s,
        "WebKit::WebGPUShaderModuleIdentifier"_s,
        "WebKit::WebGPUTextureIdentifier"_s,
        "WebKit::WebGPUTextureViewIdentifier"_s,
        "WebKit::WebGPUXRBindingIdentifier"_s,
        "WebKit::WebGPUXRProjectionLayerIdentifier"_s,
        "WebKit::WebGPUXRSubImageIdentifier"_s,
        "WebKit::WebGPUXRViewIdentifier"_s,
        "WebKit::WebPageProxyIdentifier"_s,
        "WebKit::WebTransportSessionIdentifier"_s,
        "WebKit::WebURLSchemeHandlerIdentifier"_s,
        "WebKit::WebUndoStepID"_s,
        "WebKit::XRDeviceIdentifier"_s,
    };
}

} // namespace IPC

#endif // ENABLE(IPC_TESTING_API)
