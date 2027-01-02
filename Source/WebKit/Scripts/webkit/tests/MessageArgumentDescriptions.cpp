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
#include "MessageArgumentDescriptions.h"

#include "MessageNames.h"

#if ENABLE(IPC_TESTING_API) || !LOG_DISABLED

namespace IPC {

std::optional<Vector<ArgumentDescription>> messageArgumentDescriptions(MessageName name)
{
    switch (name) {
#if USE(AVFOUNDATION)
    case MessageName::TestWithCVPixelBuffer_SendCVPixelBuffer:
        return Vector<ArgumentDescription> {
            { "s0"_s, "RetainPtr<CVPixelBufferRef>"_s },
        };
    case MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBuffer:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBufferReply:
        return Vector<ArgumentDescription> {
            { "r0"_s, "RetainPtr<CVPixelBufferRef>"_s },
        };
#endif
    case MessageName::TestWithDeferSendingOption_NoOptions:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithDeferSendingOption_NoIndices:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithDeferSendingOption_OneIndex:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithDeferSendingOption_MultipleIndices:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
            { "foo"_s, "int"_s },
            { "bar"_s, "int"_s },
            { "baz"_s, "int"_s },
        };
    case MessageName::TestWithDispatchedFromAndTo_AlwaysEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithDispatchedFromAndTo_UntrustedOrigin:
        return Vector<ArgumentDescription> {
            { "origin"_s, "IPC::Untrusted<WebCore::SecurityOriginData>"_s },
        };
    case MessageName::TestWithEnabledBy_AlwaysEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithEnabledBy_ConditionallyEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithEnabledBy_ConditionallyEnabledAnd:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithEnabledBy_ConditionallyEnabledOr:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithEnabledByAndConjunction_AlwaysEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithEnabledByOrConjunction_AlwaysEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#if PLATFORM(COCOA)
    case MessageName::TestWithIfMessage_LoadURL:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#endif
#if PLATFORM(GTK)
    case MessageName::TestWithIfMessage_LoadURL:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
            { "value"_s, "int64_t"_s },
        };
#endif
    case MessageName::TestWithImageData_SendImageData:
        return Vector<ArgumentDescription> {
            { "s0"_s, "RefPtr<WebCore::ImageData>"_s },
        };
    case MessageName::TestWithImageData_ReceiveImageData:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithImageData_SendBitmapOrText:
        return Vector<ArgumentDescription> {
            { "content"_s, "Variant<String, WebCore::ShareableBitmapHandle>"_s },
        };
    case MessageName::TestWithImageData_ReceiveImageDataReply:
        return Vector<ArgumentDescription> {
            { "r0"_s, "RefPtr<WebCore::ImageData>"_s },
        };
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithLegacyReceiver_LoadURL:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithLegacyReceiver_LoadSomething:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithLegacyReceiver_TouchEvent:
        return Vector<ArgumentDescription> {
            { "event"_s, "WebKit::WebTouchEvent"_s },
        };
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithLegacyReceiver_AddEvent:
        return Vector<ArgumentDescription> {
            { "event"_s, "WebKit::WebTouchEvent"_s },
        };
#endif
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithLegacyReceiver_LoadSomethingElse:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#endif
    case MessageName::TestWithLegacyReceiver_DidReceivePolicyDecision:
        return Vector<ArgumentDescription> {
            { "frameID"_s, "uint64_t"_s },
            { "listenerID"_s, "uint64_t"_s },
            { "policyAction"_s, "uint32_t"_s },
        };
    case MessageName::TestWithLegacyReceiver_Close:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithLegacyReceiver_PreferencesDidChange:
        return Vector<ArgumentDescription> {
            { "store"_s, "WebKit::WebPreferencesStore"_s },
        };
    case MessageName::TestWithLegacyReceiver_SendDoubleAndFloat:
        return Vector<ArgumentDescription> {
            { "d"_s, "double"_s },
            { "f"_s, "float"_s },
        };
    case MessageName::TestWithLegacyReceiver_SendInts:
        return Vector<ArgumentDescription> {
            { "ints"_s, "Vector<uint64_t>"_s },
            { "intVectors"_s, "Vector<Vector<uint64_t>>"_s },
        };
    case MessageName::TestWithLegacyReceiver_CreatePlugin:
        return Vector<ArgumentDescription> {
            { "pluginInstanceID"_s, "uint64_t"_s },
            { "parameters"_s, "WebKit::Plugin::Parameters"_s },
        };
    case MessageName::TestWithLegacyReceiver_RunJavaScriptAlert:
        return Vector<ArgumentDescription> {
            { "frameID"_s, "uint64_t"_s },
            { "message"_s, "String"_s },
        };
    case MessageName::TestWithLegacyReceiver_GetPlugins:
        return Vector<ArgumentDescription> {
            { "refresh"_s, "bool"_s },
        };
    case MessageName::TestWithLegacyReceiver_GetPluginProcessConnection:
        return Vector<ArgumentDescription> {
            { "pluginPath"_s, "String"_s },
        };
    case MessageName::TestWithLegacyReceiver_TestMultipleAttributes:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithLegacyReceiver_TestParameterAttributes:
        return Vector<ArgumentDescription> {
            { "foo"_s, "uint64_t"_s },
            { "bar"_s, "double"_s },
            { "baz"_s, "double"_s },
        };
    case MessageName::TestWithLegacyReceiver_TemplateTest:
        return Vector<ArgumentDescription> {
            { "a"_s, "HashMap<String, std::pair<String, uint64_t>>"_s },
        };
    case MessageName::TestWithLegacyReceiver_SetVideoLayerID:
        return Vector<ArgumentDescription> {
            { "videoLayerID"_s, "WebCore::PlatformLayerIdentifier"_s },
        };
    case MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertion:
        return Vector<ArgumentDescription> {
            { "ping"_s, "NotDispatchableFromWebContent"_s },
        };
#if PLATFORM(MAC)
    case MessageName::TestWithLegacyReceiver_DidCreateWebProcessConnection:
        return Vector<ArgumentDescription> {
            { "connectionIdentifier"_s, "MachSendRight"_s },
            { "flags"_s, "OptionSet<WebKit::SelectionFlags>"_s },
        };
    case MessageName::TestWithLegacyReceiver_InterpretKeyEvent:
        return Vector<ArgumentDescription> {
            { "type"_s, "uint32_t"_s },
        };
#endif
#if ENABLE(DEPRECATED_FEATURE)
    case MessageName::TestWithLegacyReceiver_DeprecatedOperation:
        return Vector<ArgumentDescription> {
            { "dummy"_s, "IPC::DummyType"_s },
        };
#endif
#if ENABLE(FEATURE_FOR_TESTING)
    case MessageName::TestWithLegacyReceiver_ExperimentalOperation:
        return Vector<ArgumentDescription> {
            { "dummy"_s, "IPC::DummyType"_s },
        };
#endif
    case MessageName::TestWithLegacyReceiver_CreatePluginReply:
        return Vector<ArgumentDescription> {
            { "result"_s, "bool"_s },
        };
    case MessageName::TestWithLegacyReceiver_RunJavaScriptAlertReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithLegacyReceiver_GetPluginsReply:
        return Vector<ArgumentDescription> {
            { "plugins"_s, "Vector<WebCore::PluginInfo>"_s },
        };
    case MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertionReply:
        return Vector<ArgumentDescription> {
            { "pong"_s, "NotDispatchableFromWebContent"_s },
        };
#if PLATFORM(MAC)
    case MessageName::TestWithLegacyReceiver_InterpretKeyEventReply:
        return Vector<ArgumentDescription> {
            { "commandName"_s, "Vector<WebCore::KeypressCommand>"_s },
        };
#endif
#endif
    case MessageName::TestWithMultiLineExtendedAttributes_AlwaysEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithMultipleDispatchedFrom_AlwaysEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithoutAttributes_LoadURL:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithoutAttributes_LoadSomething:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION || SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithoutAttributes_TouchEvent:
        return Vector<ArgumentDescription> {
            { "event"_s, "WebKit::WebTouchEvent"_s },
        };
#endif
#if (ENABLE(TOUCH_EVENTS) && (NESTED_MESSAGE_CONDITION && SOME_OTHER_MESSAGE_CONDITION))
    case MessageName::TestWithoutAttributes_AddEvent:
        return Vector<ArgumentDescription> {
            { "event"_s, "WebKit::WebTouchEvent"_s },
        };
#endif
#if ENABLE(TOUCH_EVENTS)
    case MessageName::TestWithoutAttributes_LoadSomethingElse:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#endif
    case MessageName::TestWithoutAttributes_DidReceivePolicyDecision:
        return Vector<ArgumentDescription> {
            { "frameID"_s, "uint64_t"_s },
            { "listenerID"_s, "uint64_t"_s },
            { "policyAction"_s, "uint32_t"_s },
        };
    case MessageName::TestWithoutAttributes_Close:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutAttributes_PreferencesDidChange:
        return Vector<ArgumentDescription> {
            { "store"_s, "WebKit::WebPreferencesStore"_s },
        };
    case MessageName::TestWithoutAttributes_SendDoubleAndFloat:
        return Vector<ArgumentDescription> {
            { "d"_s, "double"_s },
            { "f"_s, "float"_s },
        };
    case MessageName::TestWithoutAttributes_SendInts:
        return Vector<ArgumentDescription> {
            { "ints"_s, "Vector<uint64_t>"_s },
            { "intVectors"_s, "Vector<Vector<uint64_t>>"_s },
        };
    case MessageName::TestWithoutAttributes_CreatePlugin:
        return Vector<ArgumentDescription> {
            { "pluginInstanceID"_s, "uint64_t"_s },
            { "parameters"_s, "WebKit::Plugin::Parameters"_s },
        };
    case MessageName::TestWithoutAttributes_RunJavaScriptAlert:
        return Vector<ArgumentDescription> {
            { "frameID"_s, "uint64_t"_s },
            { "message"_s, "String"_s },
        };
    case MessageName::TestWithoutAttributes_GetPlugins:
        return Vector<ArgumentDescription> {
            { "refresh"_s, "bool"_s },
        };
    case MessageName::TestWithoutAttributes_GetPluginProcessConnection:
        return Vector<ArgumentDescription> {
            { "pluginPath"_s, "String"_s },
        };
    case MessageName::TestWithoutAttributes_TestMultipleAttributes:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutAttributes_TestParameterAttributes:
        return Vector<ArgumentDescription> {
            { "foo"_s, "uint64_t"_s },
            { "bar"_s, "double"_s },
            { "baz"_s, "double"_s },
        };
    case MessageName::TestWithoutAttributes_TemplateTest:
        return Vector<ArgumentDescription> {
            { "a"_s, "HashMap<String, std::pair<String, uint64_t>>"_s },
        };
    case MessageName::TestWithoutAttributes_SetVideoLayerID:
        return Vector<ArgumentDescription> {
            { "videoLayerID"_s, "WebCore::PlatformLayerIdentifier"_s },
        };
    case MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertion:
        return Vector<ArgumentDescription> {
            { "ping"_s, "NotDispatchableFromWebContent"_s },
        };
#if PLATFORM(MAC)
    case MessageName::TestWithoutAttributes_DidCreateWebProcessConnection:
        return Vector<ArgumentDescription> {
            { "connectionIdentifier"_s, "MachSendRight"_s },
            { "flags"_s, "OptionSet<WebKit::SelectionFlags>"_s },
        };
    case MessageName::TestWithoutAttributes_InterpretKeyEvent:
        return Vector<ArgumentDescription> {
            { "type"_s, "uint32_t"_s },
        };
#endif
#if ENABLE(DEPRECATED_FEATURE)
    case MessageName::TestWithoutAttributes_DeprecatedOperation:
        return Vector<ArgumentDescription> {
            { "dummy"_s, "IPC::DummyType"_s },
        };
#endif
#if ENABLE(FEATURE_FOR_TESTING)
    case MessageName::TestWithoutAttributes_ExperimentalOperation:
        return Vector<ArgumentDescription> {
            { "dummy"_s, "IPC::DummyType"_s },
        };
#endif
    case MessageName::TestWithoutAttributes_CreatePluginReply:
        return Vector<ArgumentDescription> {
            { "result"_s, "bool"_s },
        };
    case MessageName::TestWithoutAttributes_RunJavaScriptAlertReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutAttributes_GetPluginsReply:
        return Vector<ArgumentDescription> {
            { "plugins"_s, "Vector<WebCore::PluginInfo>"_s },
        };
    case MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertionReply:
        return Vector<ArgumentDescription> {
            { "pong"_s, "NotDispatchableFromWebContent"_s },
        };
#if PLATFORM(MAC)
    case MessageName::TestWithoutAttributes_InterpretKeyEventReply:
        return Vector<ArgumentDescription> {
            { "commandName"_s, "Vector<WebCore::KeypressCommand>"_s },
        };
#endif
#endif
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgument:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgument:
        return Vector<ArgumentDescription> {
            { "argument"_s, "String"_s },
        };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply:
        return Vector<ArgumentDescription> {
            { "argument"_s, "String"_s },
        };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument:
        return Vector<ArgumentDescription> {
            { "argument"_s, "String"_s },
        };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReplyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgumentReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "String"_s },
        };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReplyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgumentReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "String"_s },
        };
    case MessageName::TestWithSemaphore_SendSemaphore:
        return Vector<ArgumentDescription> {
            { "s0"_s, "IPC::Semaphore"_s },
        };
    case MessageName::TestWithSemaphore_ReceiveSemaphore:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSemaphore_ReceiveSemaphoreReply:
        return Vector<ArgumentDescription> {
            { "r0"_s, "IPC::Semaphore"_s },
        };
    case MessageName::TestWithSpanOfConst_TestSpanOfConstFloat:
        return Vector<ArgumentDescription> {
            { "floats"_s, "std::span<const float>"_s },
        };
    case MessageName::TestWithSpanOfConst_TestSpanOfConstFloatSegments:
        return Vector<ArgumentDescription> {
            { "floatSegments"_s, "std::span<const WebCore::FloatSegment>"_s },
        };
    case MessageName::TestWithStream_SendString:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithStream_SendStringAsync:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithStream_SendStringSync:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithStream_CallWithIdentifier:
        return Vector<ArgumentDescription> { };
#if PLATFORM(COCOA)
    case MessageName::TestWithStream_SendMachSendRight:
        return Vector<ArgumentDescription> {
            { "a1"_s, "MachSendRight"_s },
        };
    case MessageName::TestWithStream_ReceiveMachSendRight:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithStream_SendAndReceiveMachSendRight:
        return Vector<ArgumentDescription> {
            { "a1"_s, "MachSendRight"_s },
        };
#endif
    case MessageName::TestWithStream_SendStringAsyncReply:
        return Vector<ArgumentDescription> {
            { "returnValue"_s, "int64_t"_s },
        };
    case MessageName::TestWithStream_CallWithIdentifierReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithStreamBatched_SendString:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithStreamBuffer_SendStreamBuffer:
        return Vector<ArgumentDescription> {
            { "stream"_s, "IPC::StreamConnectionBuffer"_s },
        };
    case MessageName::TestWithStreamServerConnectionHandle_SendStreamServerConnection:
        return Vector<ArgumentDescription> {
            { "handle"_s, "IPC::StreamServerConnectionHandle"_s },
        };
    case MessageName::TestWithStreamSwift_SendString:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithStreamSwift_SendStringSync:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithStreamSwiftEnabledBy_SendString:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithStringImpl_TestStringImpl:
        return Vector<ArgumentDescription> {
            { "string"_s, "RefPtr<StringImpl>"_s },
        };
    case MessageName::TestWithStringImpl_TestStringImplWithReply:
        return Vector<ArgumentDescription> {
            { "string"_s, "RefPtr<StringImpl>"_s },
        };
    case MessageName::TestWithStringImpl_TestStringImplWithReplyReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "RefPtr<StringImpl>"_s },
        };
    case MessageName::TestWithSuperclass_LoadURL:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
#if ENABLE(TEST_FEATURE)
    case MessageName::TestWithSuperclass_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "twoStateEnum"_s, "WebKit::TestTwoStateEnum"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageAnyThread:
        return Vector<ArgumentDescription> {
            { "twoStateEnum"_s, "WebKit::TestTwoStateEnum"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithNoArguments:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArguments:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithConnection:
        return Vector<ArgumentDescription> {
            { "value"_s, "int"_s },
        };
#endif
    case MessageName::TestWithSuperclass_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSuperclass_TestSynchronousMessage:
        return Vector<ArgumentDescription> {
            { "value"_s, "bool"_s },
        };
    case MessageName::TestWithSuperclass_TestMessageWithMessageName:
        return Vector<ArgumentDescription> {
            { "messageName"_s, "IPC::MessageName"_s },
        };
#if ENABLE(TEST_FEATURE)
    case MessageName::TestWithSuperclass_TestAsyncMessageReply:
        return Vector<ArgumentDescription> {
            { "result"_s, "uint64_t"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageAnyThreadReply:
        return Vector<ArgumentDescription> {
            { "result"_s, "uint64_t"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithNoArgumentsReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArgumentsReply:
        return Vector<ArgumentDescription> {
            { "flag"_s, "bool"_s },
            { "value"_s, "uint64_t"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithConnectionReply:
        return Vector<ArgumentDescription> {
            { "flag"_s, "bool"_s },
        };
#endif
    case MessageName::TestWithSuperclassAndWantsAsyncDispatch_LoadURL:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSuperclassAndWantsDispatch_LoadURL:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithSuperclassAndWantsDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwift_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwift_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwift_TestMessageWithAliasedParameter:
        return Vector<ArgumentDescription> {
            { "frameState"_s, "Ref<WebKit::FrameState>"_s },
        };
    case MessageName::TestWithSwift_TestThrowingMessageWithReply:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwift_TestThrowingMessageWithoutReply:
        return Vector<ArgumentDescription> {
            { "frameState"_s, "Ref<WebKit::FrameState>"_s },
            { "frameID"_s, "WebCore::FrameIdentifier"_s },
        };
    case MessageName::TestWithSwift_TestMessageWithEmptyReply:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwift_TestAsyncMessageReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwift_TestMessageWithEmptyReplyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftConditionally_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftConditionally_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftConditionally_TestAsyncMessageReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessageReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftIPC_NoArguments:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPC_OneArgument:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPC_WithAsyncReply:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPC_WithTwoReplies:
        return Vector<ArgumentDescription> {
            { "text"_s, "String"_s },
        };
    case MessageName::TestWithSwiftIPC_WithOptional:
        return Vector<ArgumentDescription> {
            { "value"_s, "std::optional<uint64_t>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithEmptyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPC_WithTypes:
        return Vector<ArgumentDescription> {
            { "point"_s, "WebKit::TestPoint"_s },
            { "identifiers"_s, "Vector<WebCore::TestIdentifier>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithKeywordNames:
        return Vector<ArgumentDescription> {
            { "protocol"_s, "uint32_t"_s },
            { "in"_s, "bool"_s },
            { "name"_s, "String"_s },
        };
    case MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine:
        return Vector<ArgumentDescription> {
            { "pointToBeWrapped"_s, "WebKit::TestPoint"_s },
            { "identifiersToBeWrapped"_s, "Vector<WebCore::TestIdentifier>"_s },
            { "optionalPointToBeWrapped"_s, "std::optional<WebKit::TestPoint>"_s },
            { "optionalValuesToBeWrapped"_s, "Vector<std::optional<uint64_t>>"_s },
        };
    case MessageName::TestWithSwiftIPC_Init:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPC_SynchronousEcho:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint32_t"_s },
        };
#if ENABLE(TEST_CONDITION)
    case MessageName::TestWithSwiftIPC_Conditional:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint8_t"_s },
        };
#endif
    case MessageName::TestWithSwiftIPC_Gated:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint16_t"_s },
        };
    case MessageName::TestWithSwiftIPC_WithAsyncReplyReply:
        return Vector<ArgumentDescription> {
            { "result"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPC_WithTwoRepliesReply:
        return Vector<ArgumentDescription> {
            { "ok"_s, "bool"_s },
            { "values"_s, "Vector<uint32_t>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithOptionalReply:
        return Vector<ArgumentDescription> {
            { "text"_s, "std::optional<String>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithEmptyReplyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPC_WithTypesReply:
        return Vector<ArgumentDescription> {
            { "point"_s, "std::optional<WebKit::TestPoint>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithKeywordNamesReply:
        return Vector<ArgumentDescription> {
            { "as"_s, "String"_s },
            { "is"_s, "bool"_s },
        };
    case MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALineReply:
        return Vector<ArgumentDescription> {
            { "replyPointToBeWrapped"_s, "std::optional<WebKit::TestPoint>"_s },
            { "replyIdentifiersToBeWrapped"_s, "Vector<WebCore::TestIdentifier>"_s },
            { "replyFlagToBeWrapped"_s, "bool"_s },
        };
    case MessageName::TestWithSwiftIPCEnabledBy_Plain:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPCEnabledBy_Gated:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPCEnabledBy_GatedByEither:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPCEnabledBy_GatedReply:
        return Vector<ArgumentDescription> {
            { "ok"_s, "bool"_s },
        };
#if ENABLE(TEST_CONDITION)
    case MessageName::TestWithSwiftIPCMessagesOnly_Notify:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPCMessagesOnly_Query:
        return Vector<ArgumentDescription> {
            { "text"_s, "String"_s },
        };
    case MessageName::TestWithSwiftIPCMessagesOnly_QueryReply:
        return Vector<ArgumentDescription> {
            { "found"_s, "bool"_s },
        };
#endif
    case MessageName::TestWithSwiftIPCStream_Draw:
        return Vector<ArgumentDescription> {
            { "x"_s, "uint32_t"_s },
            { "y"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPCStream_ReadBack:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPCStream_Finish:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPCStream_SetLabel:
        return Vector<ArgumentDescription> {
            { "label"_s, "String"_s },
        };
    case MessageName::TestWithSwiftIPCStream_FinishReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftTypes_MessageWithoutReply:
        return Vector<ArgumentDescription> {
            { "value"_s, "uint32_t"_s },
            { "name"_s, "String"_s },
            { "values"_s, "Vector<uint64_t>"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithoutParameters:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftTypes_MessageWithReply:
        return Vector<ArgumentDescription> {
            { "payload"_s, "WebKit::TestSwiftStruct"_s },
            { "delta"_s, "std::optional<int32_t>"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithMultipleReplies:
        return Vector<ArgumentDescription> {
            { "names"_s, "Vector<String>"_s },
            { "frameID"_s, "Markable<WebCore::FrameIdentifier>"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithEmptyReply:
        return Vector<ArgumentDescription> {
            { "frameID"_s, "WebCore::FrameIdentifier"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithRefs:
        return Vector<ArgumentDescription> {
            { "object"_s, "Ref<WebKit::TestSwiftRefCountedClass>"_s },
            { "optionalObject"_s, "RefPtr<WebKit::TestSwiftRefCountedClass>"_s },
            { "objects"_s, "Vector<Ref<WebKit::TestSwiftRefCountedClass>>"_s },
        };
    case MessageName::TestWithSwiftTypes_SynchronousMessage:
        return Vector<ArgumentDescription> {
            { "kind"_s, "WebKit::TestSwiftEnum"_s },
            { "options"_s, "OptionSet<WebKit::TestSwiftOptionSet>"_s },
        };
    case MessageName::TestWithSwiftTypes_SynchronousMessageWithoutParameters:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftTypes_MessageWithCxxTypes:
        return Vector<ArgumentDescription> {
            { "frameState"_s, "Ref<WebKit::FrameState>"_s },
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithReplyReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "WebKit::TestSwiftStruct"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithMultipleRepliesReply:
        return Vector<ArgumentDescription> {
            { "found"_s, "bool"_s },
            { "matches"_s, "Vector<String>"_s },
            { "score"_s, "std::optional<double>"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithEmptyReplyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftTypes_MessageWithRefsReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "RefPtr<WebKit::TestSwiftRefCountedClass>"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithCxxTypesReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessage:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
            { "values"_s, "Vector<uint32_t>"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageWithoutReply:
        return Vector<ArgumentDescription> {
            { "value"_s, "std::optional<uint64_t>"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage:
        return Vector<ArgumentDescription> {
            { "payload"_s, "WebKit::TestSwiftStruct"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedMessageReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessageReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithValidator_AlwaysEnabled:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithValidator_EnabledIfPassValidation:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithValidator_EnabledIfSomeFeatureEnabledAndPassValidation:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithValidator_MessageWithReply:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithValidator_MessageWithReplyReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "String"_s },
            { "value"_s, "double"_s },
        };
    case MessageName::TestWithWantsAsyncDispatch_TestMessage:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithWantsAsyncDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithWantsDispatch_TestMessage:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    case MessageName::TestWithWantsDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "param"_s, "uint32_t"_s },
        };
    case MessageName::TestWithWantsDispatchNoSyncMessages_TestMessage:
        return Vector<ArgumentDescription> {
            { "url"_s, "String"_s },
        };
    default:
        break;
    }
    return std::nullopt;
}

std::optional<Vector<ArgumentDescription>> messageReplyArgumentDescriptions(MessageName name)
{
    switch (name) {
#if USE(AVFOUNDATION)
    case MessageName::TestWithCVPixelBuffer_ReceiveCVPixelBuffer:
        return Vector<ArgumentDescription> {
            { "r0"_s, "RetainPtr<CVPixelBufferRef>"_s },
        };
#endif
    case MessageName::TestWithImageData_ReceiveImageData:
        return Vector<ArgumentDescription> {
            { "r0"_s, "RefPtr<WebCore::ImageData>"_s },
        };
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithLegacyReceiver_CreatePlugin:
        return Vector<ArgumentDescription> {
            { "result"_s, "bool"_s },
        };
    case MessageName::TestWithLegacyReceiver_RunJavaScriptAlert:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithLegacyReceiver_GetPlugins:
        return Vector<ArgumentDescription> {
            { "plugins"_s, "Vector<WebCore::PluginInfo>"_s },
        };
    case MessageName::TestWithLegacyReceiver_GetPluginProcessConnection:
        return Vector<ArgumentDescription> {
            { "connectionHandle"_s, "IPC::Connection::Handle"_s },
        };
    case MessageName::TestWithLegacyReceiver_TestMultipleAttributes:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithLegacyReceiver_OpaqueTypeSecurityAssertion:
        return Vector<ArgumentDescription> {
            { "pong"_s, "NotDispatchableFromWebContent"_s },
        };
#if PLATFORM(MAC)
    case MessageName::TestWithLegacyReceiver_InterpretKeyEvent:
        return Vector<ArgumentDescription> {
            { "commandName"_s, "Vector<WebCore::KeypressCommand>"_s },
        };
#endif
#endif
#if (ENABLE(WEBKIT2) && (NESTED_MASTER_CONDITION || MASTER_OR && MASTER_AND))
    case MessageName::TestWithoutAttributes_CreatePlugin:
        return Vector<ArgumentDescription> {
            { "result"_s, "bool"_s },
        };
    case MessageName::TestWithoutAttributes_RunJavaScriptAlert:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutAttributes_GetPlugins:
        return Vector<ArgumentDescription> {
            { "plugins"_s, "Vector<WebCore::PluginInfo>"_s },
        };
    case MessageName::TestWithoutAttributes_GetPluginProcessConnection:
        return Vector<ArgumentDescription> {
            { "connectionHandle"_s, "IPC::Connection::Handle"_s },
        };
    case MessageName::TestWithoutAttributes_TestMultipleAttributes:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutAttributes_OpaqueTypeSecurityAssertion:
        return Vector<ArgumentDescription> {
            { "pong"_s, "NotDispatchableFromWebContent"_s },
        };
#if PLATFORM(MAC)
    case MessageName::TestWithoutAttributes_InterpretKeyEvent:
        return Vector<ArgumentDescription> {
            { "commandName"_s, "Vector<WebCore::KeypressCommand>"_s },
        };
#endif
#endif
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndEmptyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithoutArgumentAndReplyWithArgument:
        return Vector<ArgumentDescription> {
            { "reply"_s, "String"_s },
        };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndEmptyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithoutUsingIPCConnection_MessageWithArgumentAndReplyWithArgument:
        return Vector<ArgumentDescription> {
            { "reply"_s, "String"_s },
        };
    case MessageName::TestWithSemaphore_ReceiveSemaphore:
        return Vector<ArgumentDescription> {
            { "r0"_s, "IPC::Semaphore"_s },
        };
    case MessageName::TestWithStream_SendStringAsync:
        return Vector<ArgumentDescription> {
            { "returnValue"_s, "int64_t"_s },
        };
    case MessageName::TestWithStream_SendStringSync:
        return Vector<ArgumentDescription> {
            { "returnValue"_s, "int64_t"_s },
        };
    case MessageName::TestWithStream_CallWithIdentifier:
        return Vector<ArgumentDescription> { };
#if PLATFORM(COCOA)
    case MessageName::TestWithStream_ReceiveMachSendRight:
        return Vector<ArgumentDescription> {
            { "r1"_s, "MachSendRight"_s },
        };
    case MessageName::TestWithStream_SendAndReceiveMachSendRight:
        return Vector<ArgumentDescription> {
            { "r1"_s, "MachSendRight"_s },
        };
#endif
    case MessageName::TestWithStreamSwift_SendStringSync:
        return Vector<ArgumentDescription> {
            { "returnValue"_s, "int64_t"_s },
        };
    case MessageName::TestWithStringImpl_TestStringImplWithReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "RefPtr<StringImpl>"_s },
        };
#if ENABLE(TEST_FEATURE)
    case MessageName::TestWithSuperclass_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "result"_s, "uint64_t"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageAnyThread:
        return Vector<ArgumentDescription> {
            { "result"_s, "uint64_t"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithNoArguments:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithMultipleArguments:
        return Vector<ArgumentDescription> {
            { "flag"_s, "bool"_s },
            { "value"_s, "uint64_t"_s },
        };
    case MessageName::TestWithSuperclass_TestAsyncMessageWithConnection:
        return Vector<ArgumentDescription> {
            { "flag"_s, "bool"_s },
        };
#endif
    case MessageName::TestWithSuperclass_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSuperclass_TestSynchronousMessage:
        return Vector<ArgumentDescription> {
            { "optionalReply"_s, "std::optional<WebKit::TestClassName>"_s },
        };
    case MessageName::TestWithSuperclassAndWantsAsyncDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSuperclassAndWantsDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwift_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwift_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwift_TestThrowingMessageWithReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwift_TestMessageWithEmptyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftConditionally_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftConditionally_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestAsyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftConditionallyAndEnabledBy_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftIPC_WithAsyncReply:
        return Vector<ArgumentDescription> {
            { "result"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPC_WithTwoReplies:
        return Vector<ArgumentDescription> {
            { "ok"_s, "bool"_s },
            { "values"_s, "Vector<uint32_t>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithOptional:
        return Vector<ArgumentDescription> {
            { "text"_s, "std::optional<String>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithEmptyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftIPC_WithTypes:
        return Vector<ArgumentDescription> {
            { "point"_s, "std::optional<WebKit::TestPoint>"_s },
        };
    case MessageName::TestWithSwiftIPC_WithKeywordNames:
        return Vector<ArgumentDescription> {
            { "as"_s, "String"_s },
            { "is"_s, "bool"_s },
        };
    case MessageName::TestWithSwiftIPC_WithArgumentAndReplyListsLongerThanALine:
        return Vector<ArgumentDescription> {
            { "replyPointToBeWrapped"_s, "std::optional<WebKit::TestPoint>"_s },
            { "replyIdentifiersToBeWrapped"_s, "Vector<WebCore::TestIdentifier>"_s },
            { "replyFlagToBeWrapped"_s, "bool"_s },
        };
    case MessageName::TestWithSwiftIPC_SynchronousEcho:
        return Vector<ArgumentDescription> {
            { "result"_s, "uint32_t"_s },
        };
    case MessageName::TestWithSwiftIPCEnabledBy_Gated:
        return Vector<ArgumentDescription> {
            { "ok"_s, "bool"_s },
        };
#if ENABLE(TEST_CONDITION)
    case MessageName::TestWithSwiftIPCMessagesOnly_Query:
        return Vector<ArgumentDescription> {
            { "found"_s, "bool"_s },
        };
#endif
    case MessageName::TestWithSwiftIPCStream_ReadBack:
        return Vector<ArgumentDescription> {
            { "values"_s, "Vector<uint32_t>"_s },
        };
    case MessageName::TestWithSwiftIPCStream_ReadBackOutOfStream:
        return Vector<ArgumentDescription> {
            { "values"_s, "Vector<uint32_t>"_s },
        };
    case MessageName::TestWithSwiftIPCStream_Finish:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftTypes_MessageWithReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "WebKit::TestSwiftStruct"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithMultipleReplies:
        return Vector<ArgumentDescription> {
            { "found"_s, "bool"_s },
            { "matches"_s, "Vector<String>"_s },
            { "score"_s, "std::optional<double>"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithEmptyReply:
        return Vector<ArgumentDescription> { };
    case MessageName::TestWithSwiftTypes_MessageWithRefs:
        return Vector<ArgumentDescription> {
            { "reply"_s, "RefPtr<WebKit::TestSwiftRefCountedClass>"_s },
        };
    case MessageName::TestWithSwiftTypes_SynchronousMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftTypes_SynchronousMessageWithoutParameters:
        return Vector<ArgumentDescription> {
            { "object"_s, "RefPtr<WebKit::TestSwiftRefCountedClass>"_s },
            { "name"_s, "String"_s },
        };
    case MessageName::TestWithSwiftTypes_MessageWithCxxTypes:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_SwiftTypedSynchronousMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "String"_s },
        };
    case MessageName::TestWithSwiftTypesOptIn_CxxTypedSynchronousMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithValidator_MessageWithReply:
        return Vector<ArgumentDescription> {
            { "reply"_s, "String"_s },
            { "value"_s, "double"_s },
        };
    case MessageName::TestWithWantsAsyncDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    case MessageName::TestWithWantsDispatch_TestSyncMessage:
        return Vector<ArgumentDescription> {
            { "reply"_s, "uint8_t"_s },
        };
    default:
        break;
    }
    return std::nullopt;
}

} // namespace WebKit

#endif // ENABLE(IPC_TESTING_API) || !LOG_DISABLED
