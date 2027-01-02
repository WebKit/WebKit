# Copyright (C) 2010-2025 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#     notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#     notice, this list of conditions and the following disclaimer in the
#     documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import collections
import itertools
import re
import sys

from webkit.opaque_ipc_types import opaque_ipc_types
from webkit.untrusted_origins import unwrap_if_untrusted, unwrap_untrusted
from webkit import parser
from webkit import swift_types
from webkit.model import BUILTIN_ATTRIBUTE, SYNCHRONOUS_ATTRIBUTE, ALLOWEDWHENWAITINGFORSYNCREPLY_ATTRIBUTE, ALLOWEDWHENWAITINGFORSYNCREPLYDURINGUNBOUNDEDIPC_ATTRIBUTE, MAINTHREADCALLBACK_ATTRIBUTE, ANYTHREADCALLBACK_ATTRIBUTE, STREAM_ATTRIBUTE, CALL_WITH_REPLY_ID_ATTRIBUTE, NOT_USING_IPC_CONNECTION_ATTRIBUTE, WANTS_DISPATCH_MESSAGE_ATTRIBUTE, WANTS_ASYNC_DISPATCH_MESSAGE_ATTRIBUTE, MessageReceiver, Message

_license_header = """/*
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
"""

NOT_STREAM_ENCODABLE_ATTRIBUTE = 'NotStreamEncodable'
NOT_STREAM_ENCODABLE_REPLY_ATTRIBUTE = 'NotStreamEncodableReply'
STREAM_BATCHED_ATTRIBUTE = 'StreamBatched'
CAN_DISPATCH_OUT_OF_ORDER_ATTRIBUTE = 'CanDispatchOutOfOrder'
REPLY_CAN_DISPATCH_OUT_OF_ORDER_ATTRIBUTE = 'ReplyCanDispatchOutOfOrder'

PROCESS_NAMES = ["UI", "Networking", "GPU", "WebContent", "Model"]

# Processes that look messages up in a table of only the messages they send or receive. The UI and WebContent processes
# send or receive most messages, so they use the complete table.
PER_PROCESS_MESSAGE_TABLES = ["GPU", "Networking", "Model"]


PROCESS_MESSAGE_TABLE_FUNCTIONS = {"GPU": "gpuProcessMessageTable", "Networking": "networkProcessMessageTable", "Model": "modelProcessMessageTable"}


def process_message_table_function(process):
    return PROCESS_MESSAGE_TABLE_FUNCTIONS[process]


def process_message_table_condition(process):
    return 'ENABLE(MODEL_PROCESS)' if process == 'Model' else None

attributes_to_generate_validators = {
    "messageAllowedWhenWaitingForSyncReply": [ALLOWEDWHENWAITINGFORSYNCREPLY_ATTRIBUTE, SYNCHRONOUS_ATTRIBUTE, STREAM_ATTRIBUTE],
    "messageAllowedWhenWaitingForUnboundedSyncReply": [ALLOWEDWHENWAITINGFORSYNCREPLYDURINGUNBOUNDEDIPC_ATTRIBUTE],
}

def receiver_enumerator_order_key(receiver_name):
    if receiver_name == 'IPC':
        return 1
    return 0


class MessageEnumerator(object):

    def __init__(self, receiver, messages):
        self.receiver = receiver
        self.messages = messages

    def __str__(self):
        if self.messages[0].has_attribute(BUILTIN_ATTRIBUTE):
            return self.messages[0].name
        return '%s_%s' % (self.receiver.name, self.messages[0].name)

    def condition(self):
        conditions = [message.condition for message in self.messages]
        if any([condition is None for condition in conditions]):
            return None
        return " || ".join(conditions)

    def synchronous(self):
        is_synchronous = self.messages[0].has_attribute(SYNCHRONOUS_ATTRIBUTE)
        assert(all([message.has_attribute(SYNCHRONOUS_ATTRIBUTE) == is_synchronous for message in self.messages]))
        return is_synchronous

    def has_async_reply(self):
        def message_has_async_reply(message):
            return (not message.is_async_reply
                    and message.reply_parameters is not None
                    and not message.has_attribute(SYNCHRONOUS_ATTRIBUTE)
                    and not self.receiver.has_attribute(NOT_USING_IPC_CONNECTION_ATTRIBUTE))
        has_async_reply = message_has_async_reply(self.messages[0])
        assert (all([message_has_async_reply(message) == has_async_reply for message in self.messages]))
        return has_async_reply

    @classmethod
    def sort_key(cls, obj):
        return obj.synchronous(), obj.has_async_reply(), receiver_enumerator_order_key(obj.receiver.name), str(obj)


def get_message_enumerators(receivers):
    enumerators = []
    for receiver in receivers:
        receiver_enumerators = {}
        for message in receiver.messages:
            if message.name not in receiver_enumerators:
                receiver_enumerators[message.name] = MessageEnumerator(receiver, messages=[message])
            else:
                receiver_enumerators[message.name].messages.append(message)
        enumerators += receiver_enumerators.values()
    assert(len(enumerators) == len(set(enumerators)))
    return sorted(enumerators, key=MessageEnumerator.sort_key)


def get_message_numbers(receivers):
    """The value of each MessageName enumerator. It does not depend on the #if conditions in .messages.in files."""
    enumerators = get_message_enumerators(receivers)
    numbers = {str(enumerator): number for number, enumerator in enumerate(enumerators)}
    assert len(numbers) == len(enumerators), 'Two messages have the same name'
    return numbers


def get_receiver_enumerators(receivers):
    return sorted((r.name for r in receivers), key=lambda n: (receiver_enumerator_order_key(n), n))


def get_receiver_numbers(receivers):
    """The value of each ReceiverName enumerator, in enumerator order."""
    return {name: number for number, name in enumerate(get_receiver_enumerators(receivers), 1)}


def messages_header_filename(receiver):
    return '%sMessages.h' % receiver.name


def surround_in_condition(string, condition, indentation=''):
    if not condition:
        return string
    return '%s#if %s\n%s%s#endif\n' % (indentation, condition, string, indentation)


def if_swift_enabled(receiver, result, swift_steps, cpp_steps):
    if receiver.swift_receiver:
        swift_steps(result)
    elif receiver.swift_receiver_build_enabled_by:
        result.append('#if ENABLE(%s)\n' % receiver.swift_receiver_build_enabled_by)
        swift_steps(result)
        if cpp_steps:
            result.append('#else // ENABLE(%s)\n' % receiver.swift_receiver_build_enabled_by)
            cpp_steps(result)
        result.append('#endif // ENABLE(%s)\n' % receiver.swift_receiver_build_enabled_by)
    elif cpp_steps:
        cpp_steps(result)


def types_that_must_be_moved():
    return [
        'IPC::ConnectionHandle',
        'IPC::Signal',
        'IPC::StreamServerConnectionHandle',
        'MachSendRight',
        'std::optional<WebKit::SharedVideoFrame>',
        'Vector<WebCore::SharedMemory::Handle>',
        'WebKit::WebGPU::ExternalTextureDescriptor',
        'WebKit::WebGPU::ImageCopyExternalImageVideoSource',
        'WebCore::GraphicsContextGL::ExternalImageSource',
        'WebCore::GraphicsContextGL::ExternalSyncSource',
        'WebCore::ProcessIdentity',
        'std::optional<WebCore::ProcessIdentity>',
        'WebKit::ConsumerSharedCARingBufferHandle',
        'WebKit::GPUProcessConnectionParameters',
        'WebKit::ModelProcessConnectionParameters',
        'WebKit::ImageBufferBackendHandle',
        'std::optional<WebKit::ImageBufferBackendHandle>',
        'WebKit::SandboxExtensionHandle',
        'Vector<WebKit::SandboxExtensionHandle>',
        'std::optional<WebKit::SandboxExtensionHandle>',
        'std::optional<Vector<WebKit::SandboxExtensionHandle>>',
        'WebKit::NetworkSessionCreationParameters',
        'WebKit::FullScreenMediaDetails',
        'WebKit::ImmersiveElementDetails',
        'WebKit::GPUProcessCreationParameters',
        'WebKit::ModelProcessCreationParameters',
        'WebKit::NetworkProcessCreationParameters',
        'WebKit::NetworkResourceLoadParameters',
        'WebKit::PreconnectRequest',
        'WebKit::WebsiteDataStoreParameters',
        'WebKit::GPUProcessSessionParameters',
        'WebKit::GoToBackForwardItemParameters',
        'WebKit::ResourceLoadStatisticsParameters',
        'WebKit::WebPageCreationParameters',
        'WebKit::WebProcessDataStoreParameters',
        'WebKit::MediaDeviceSandboxExtensions',
        'WebKit::WebIDBResult',
        'WebKit::LoadParameters',
        'WebKit::AdditionalFonts',
        'WebKit::DisplayListData',
        'WebCore::MediaSamplesBlock',
        'WebCore::ShareableBitmapHandle',
        'WebCore::ShareableResourceHandle',
        'WebCore::ShareableSpatialImage',
        'WebCore::SharedMemory::Handle',
        'WebKit::SharedVideoFrame',
        'WebKit::SharedVideoFrame::Buffer',
        'WebKit::UpdateInfo',
        'WebKit::WebProcessCreationParameters',
        'WebKit::RemoteLayerBackingStoreProperties',
        'WebModel::ImageAsset',
        'WebModel::UpdateTextureDescriptor',
        'Vector<WebModel::UpdateTextureDescriptor>',
        'Win32Handle',
        'std::optional<MachSendRight>',
        'std::optional<WebCore::ShareableBitmapHandle>',
        'std::optional<WebKit::ShareableResource::Handle>',
        'std::optional<WebCore::SharedMemory::Handle>',
        'std::optional<WebKit::SharedVideoFrame::Buffer>',
        'std::optional<Win32Handle>',
        'WebKit::ImageBufferSetPrepareBufferForDisplayOutputData',
        'HashMap<WebKit::ImageBufferSetIdentifier, std::unique_ptr<WebKit::BufferSetBackendHandle>>',
        'WebCore::DMABufBufferAttributes',
        'std::optional<WebCore::DMABufBufferAttributes>',
        'WebCore::DocumentSyncSerializationData',
        'WebCore::FrameTreeSyncSerializationData',
    ]


def split_template_arguments(arguments):
    result = []
    depth = 0
    start = 0
    for index, character in enumerate(arguments):
        if character == '<':
            depth += 1
        elif character == '>':
            depth -= 1
        elif character == ',' and depth == 0:
            result.append(arguments[start:index].strip())
            start = index + 1
    result.append(arguments[start:].strip())
    return result


def type_must_be_moved(type):
    if type in types_that_must_be_moved():
        return True

    variant_match = re.match(r'^Variant<(.*)>$', type)
    if variant_match:
        return any(type_must_be_moved(argument) for argument in split_template_arguments(variant_match.group(1)))

    return False


builtin_types = frozenset([
    'bool',
    'float',
    'double',
    'uint8_t',
    'uint16_t',
    'uint32_t',
    'uint64_t',
    'int8_t',
    'int16_t',
    'int32_t',
    'int64_t',
    'size_t',
    'WebCore::TrackID',
])


# Argument types that a message borrows from its sender without a ref: the constructor takes the raw pointer
# type, and the message holds it as the member type, which encodes the same way. The receiver still decodes
# the argument type.
borrowed_argument_types = {
    'RefPtr<StringImpl>': ('StringImpl*', 'StringView', '<wtf/text/StringView.h>'),
}


def function_parameter_type(type, kind, for_reply=False):
    type = unwrap_if_untrusted(type)

    # Don't use references for built-in types.
    if type in builtin_types:
        return type

    if type in borrowed_argument_types and not for_reply:
        return borrowed_argument_types[type][0]

    if kind.startswith('enum:'):
        return type

    if type_must_be_moved(type) or for_reply:
        return '%s&&' % type

    return 'const %s&' % type


def function_parameter_requires_suppress_forward_decl(type, kind, for_reply=False):
    type = unwrap_if_untrusted(type)
    return not (
        type in builtin_types or
        kind.startswith('enum:') or
        type in types_that_cannot_be_forward_declared() or
        type_must_be_moved(type)
    )


def arguments_constructor_name(type, name):
    if type_must_be_moved(unwrap_if_untrusted(type)):
        return 'WTF::move(%s)' % name

    return name


# A message owns arguments passed by rvalue reference, which move into members held by value.
def constructor_parameter_name(type, name):
    return name + 'MoveIn' if type.endswith('&&') else name


def constructor_parameter(type, name):
    return '%s %s' % (type, constructor_parameter_name(type, name))


def member_type(argument_type, type):
    argument_type = unwrap_if_untrusted(argument_type)
    if argument_type in borrowed_argument_types:
        return borrowed_argument_types[argument_type][1]
    return type[:-2] if type.endswith('&&') else type


def message_to_struct_declaration(receiver, message):
    result = []
    function_parameters = [(function_parameter_type(x.type, x.kind), x.name) for x in message.parameters]
    requires_suppress_forward_decl = [function_parameter_requires_suppress_forward_decl(x.type, x.kind) for x in message.parameters]

    result.append('class %s {\n' % message.name)
    result.append('public:\n')
    result.append('    using Arguments = std::tuple<%s>;\n' % ', '.join([parameter.type for parameter in message.parameters]))
    result.append('\n')
    result.append('    static constexpr IPC::MessageName name() { return IPC::MessageName::%s_%s; }\n' % (receiver.name, message.name))
    result.append('    static constexpr bool isSync = %s;\n' % ('false', 'true')[message.reply_parameters is not None and message.has_attribute(SYNCHRONOUS_ATTRIBUTE)])
    result.append('    static constexpr bool canDispatchOutOfOrder = %s;\n' % ('false', 'true')[message.has_attribute(CAN_DISPATCH_OUT_OF_ORDER_ATTRIBUTE)])
    result.append('    static constexpr bool replyCanDispatchOutOfOrder = %s;\n' % ('false', 'true')[message.reply_parameters is not None and message.has_attribute(REPLY_CAN_DISPATCH_OUT_OF_ORDER_ATTRIBUTE)])
    result.append(f'    static constexpr bool deferSendingIfSuspended = {"true" if message.coalescing_key_indices is not None else "false"};\n')
    if receiver.has_attribute(STREAM_ATTRIBUTE):
        result.append('    static constexpr bool isStreamEncodable = %s;\n' % ('true', 'false')[message.has_attribute(NOT_STREAM_ENCODABLE_ATTRIBUTE)])
        if message.reply_parameters is not None:
            result.append('    static constexpr bool isReplyStreamEncodable = %s;\n' % ('true', 'false')[message.has_attribute(NOT_STREAM_ENCODABLE_REPLY_ATTRIBUTE)])
            if message.has_attribute(STREAM_BATCHED_ATTRIBUTE):
                sys.stderr.write("Error: %s::%s has a reply but is marked as batched. Messages with replies are intended to be sent without latency.\n" % (receiver.name, message.name))
                sys.exit(1)
        result.append('    static constexpr bool isStreamBatched = %s;\n' % ('false', 'true')[message.has_attribute(STREAM_BATCHED_ATTRIBUTE)])

    result.append('\n')
    if message.reply_parameters != None:
        if not message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
            result.append('    static IPC::MessageName asyncMessageReplyName() { return IPC::MessageName::%s_%sReply; }\n' % (receiver.name, message.name))
        if message.has_attribute(MAINTHREADCALLBACK_ATTRIBUTE):
            result.append('    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::MainThread;\n')
        elif message.has_attribute(ANYTHREADCALLBACK_ATTRIBUTE):
            result.append('    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::AnyThread;\n')
        else:
            result.append('    static constexpr auto callbackThread = WTF::CompletionHandlerCallThread::ConstructionThread;\n')
        result.append('    using ReplyArguments = std::tuple<%s>;\n' % ', '.join([parameter.type for parameter in message.reply_parameters]))
        result.append('    using Reply = CompletionHandler<void(%s)>;\n' % ', '.join([function_parameter_type(x.type, x.kind, True) for x in message.reply_parameters]))
        if not message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
            if len(message.reply_parameters) == 0:
                result.append('    using Promise = WTF::NativePromise<void, IPC::Error>;\n')
            elif len(message.reply_parameters) == 1:
                result.append('    using Promise = WTF::NativePromise<%s, IPC::Error>;\n' % message.reply_parameters[0].type)
            else:
                result.append('    using Promise = WTF::NativePromise<std::tuple<%s>, IPC::Error>;\n' % ', '.join([parameter.type for parameter in message.reply_parameters]))

    result.append('    %s%s(%s)\n' % (len(message.parameters) == 1 and 'explicit ' or '', message.name, ', '.join([constructor_parameter(*x) for x in function_parameters])))
    for i in range(len(message.parameters)):
        parameter = message.parameters[i]
        result.append('        %s m_%s(%s)\n' % (',' if i else ':', parameter.name, arguments_constructor_name(parameter.type, constructor_parameter_name(*function_parameters[i]))))
    result.append('    {\n')
    result += generate_dispatched_for_x(receiver.receiver_dispatched_from, spacing='        ')
    result.append('    }\n\n')

    if message.coalescing_key_indices is not None:
        if message.coalescing_key_indices:
            result.append('    void encodeCoalescingKey(IPC::Encoder& encoder) const\n')
            result.append('    {\n')
            for i in message.coalescing_key_indices:
                result.append('        ')
                if requires_suppress_forward_decl[i]:
                    result.append('SUPPRESS_FORWARD_DECL_ARG ')
                result.append('encoder << m_%s;\n' % message.parameters[i].name)
        else:
            result.append('    void encodeCoalescingKey(IPC::Encoder&) const\n')
            result.append('    {\n')
        result.append('    }\n')
        result.append('\n')

    result.append('    template<typename Encoder>\n')
    result.append('    void encode(Encoder& encoder)\n')
    result.append('    {\n')
    for i in range(len(message.parameters)):
        parameter = message.parameters[i]
        if message.is_async_reply:
            # Extract original message name (remove 'Reply' suffix)
            original_message_name = message.name[:-5] if message.name.endswith('Reply') else message.name
            if not opaque_ipc_types.reply_webcontent_dispatchable(receiver.name, original_message_name, parameter.name, unwrap_if_untrusted(parameter.type)):
                result.append('        ASSERT(!isInWebProcess());\n')
        else:
            if not opaque_ipc_types.webcontent_dispatchable(receiver.name, message.name, parameter.name, unwrap_if_untrusted(parameter.type)):
                result.append('        ASSERT(!isInWebProcess());\n')
        result.append('        ')
        if requires_suppress_forward_decl[i]:
            result.append('SUPPRESS_FORWARD_DECL_ARG ')
        if type_must_be_moved(unwrap_if_untrusted(parameter.type)):
            result.append('encoder << WTF::move(m_%s);\n' % parameter.name)
        else:
            result.append('encoder << m_%s;\n' % parameter.name)
    result.append('    }\n')
    result.append('\n')
    result.append('private:\n')
    for i in range(len(function_parameters)):
        parameter = function_parameters[i]
        result.append('    ')
        if requires_suppress_forward_decl[i]:
            result.append('SUPPRESS_FORWARD_DECL_MEMBER ')
        result.append('%s m_%s;\n' % (member_type(message.parameters[i].type, parameter[0]), parameter[1]))
    result.append('};\n')
    return surround_in_condition(''.join(result), message.condition)


def atomic_object_identifier(type):
    # FIXME: This can be derived from *.serialization.in files.
    atomic_object_identifiers = [
        'WebCore::FileSystemHandleIdentifier',
        'WebCore::FileSystemSyncAccessHandleIdentifier',
        'WebCore::FileSystemWritableFileStreamIdentifier',
        'WebCore::IDBDatabaseConnectionIdentifier',
        'WebCore::IDBIndexIdentifier',
        'WebCore::IDBObjectStoreIdentifierType',
        'WebCore::IDBObjectStoreIdentifier',
        'WebCore::LibWebRTCSocketIdentifier',
        'WebCore::PendingStreamIdentifier',
        'WebCore::RenderingResourceIdentifier',
        'WebCore::ResourceLoaderIdentifier',
        'WebCore::SamplesRendererTrackIdentifier',
        'WebCore::ServiceWorkerIdentifier',
        'WebCore::ServiceWorkerJobIdentifier',
        'WebCore::ServiceWorkerRegistrationIdentifier',
        'WebCore::WebSocketIdentifier',
        'WebCore::WebTransportSendGroupIdentifier',
        'WebCore::WebTransportStreamIdentifier',
        'WebKit::WebModelIdentifier',
        'WebKit::GPUProcessConnectionIdentifier',
        'WebKit::LibWebRTCResolverIdentifier',
        'WebKit::LogStreamIdentifier',
        'WebKit::QuotaIncreaseRequestIdentifier',
        'WebKit::RemoteRenderingBackendIdentifier',
        'WebKit::RemoteGraphicsContextIdentifier',
        'WebKit::RemoteGradientIdentifier',
        'WebKit::RemoteFreeformGradientIdentifier',
        'WebKit::RemoteMeshGradientIdentifier',
        'WebKit::RemoteDisplayListIdentifier',
        'WebKit::RemoteDisplayListRecorderIdentifier',
        'WebKit::RemoteMediaResourceIdentifier',
        'WebKit::RemotePathImplIdentifier',
        'WebKit::RemoteSerializedImageBufferIdentifier',
        'WebKit::RemoteSnapshotRecorderIdentifier',
        'WebKit::RemoteVideoFrameIdentifier',
        'WebKit::RendererBufferIdentifier',
        'WebKit::StorageAreaIdentifier',
        'WebKit::WebGPUIdentifier',
        'WebKit::WebGPUAdapterIdentifier',
        'WebKit::WebGPUBindGroupIdentifier',
        'WebKit::WebGPUBindGroupLayoutIdentifier',
        'WebKit::WebGPUBufferIdentifier',
        'WebKit::WebGPUCommandBufferIdentifier',
        'WebKit::WebGPUCommandEncoderIdentifier',
        'WebKit::WebGPUCompositorIntegrationIdentifier',
        'WebKit::WebGPUComputePassEncoderIdentifier',
        'WebKit::WebGPUComputePipelineIdentifier',
        'WebKit::WebGPUDeviceIdentifier',
        'WebKit::WebGPUExternalTextureIdentifier',
        'WebKit::WebGPUPipelineLayoutIdentifier',
        'WebKit::WebGPUPresentationContextIdentifier',
        'WebKit::WebGPUQuerySetIdentifier',
        'WebKit::WebGPUQueueIdentifier',
        'WebKit::WebGPURenderBundleIdentifier',
        'WebKit::WebGPURenderBundleEncoderIdentifier',
        'WebKit::WebGPURenderPassEncoderIdentifier',
        'WebKit::WebGPURenderPipelineIdentifier',
        'WebKit::WebGPUSamplerIdentifier',
        'WebKit::WebGPUShaderModuleIdentifier',
        'WebKit::WebGPUTextureIdentifier',
        'WebKit::WebGPUTextureViewIdentifier',
        'WebKit::WebGPUXRBindingIdentifier',
        'WebKit::WebGPUXRProjectionLayerIdentifier',
        'WebKit::WebGPUXRSubImageIdentifier',
        'WebKit::WebGPUXRViewIdentifier',
        'WebKit::RemoteGPUIdentifier',
        'WebKit::RemoteRenderingBackendIdentifier',
        'WebKit::RemoteGraphicsContextGLIdentifier',
        'WebKit::VideoEncoderIdentifier',
        'WebKit::VideoDecoderIdentifier',
    ]
    if type in atomic_object_identifiers:
        return 'Atomic'
    return ''

def forward_declaration(namespace, kind_and_type):
    kind, type = kind_and_type

    qualified_name = '%s::%s' % (namespace, type)
    if kind == 'struct':
        return 'struct %s' % type
    elif kind.startswith('enum:'):
        return 'enum class %s : %s' % (type, kind[5:])
    elif qualified_name in serialized_identifiers():
        return 'struct ' + type + 'Type;\nusing ' + type + ' = ' + atomic_object_identifier(qualified_name) + 'ObjectIdentifier<' + type + 'Type>'
    elif qualified_name in serialized_identifiers():
        return 'struct ' + type + 'Type;\nusing ' + type + ' = ' + atomic_object_identifier(qualified_name) + 'ObjectIdentifier<' + type + 'Type>'
    else:
        return 'class %s' % type


def forward_declarations_for_namespace(namespace, kind_and_types):
    result = []
    if namespace != '':
        result.append('namespace %s {\n' % namespace)
    result += ['%s;\n' % forward_declaration(namespace, x) for x in sorted(kind_and_types)]
    if namespace != '':
        result.append('}\n')
    return ''.join(result)


# When updating this list, run "make -C Source/WebKit/Scripts/webkit/tests" to keep the webkitpy tests passing.
def serialized_identifiers():
    # FIXME: This can be derived from *.serialization.in files.
    return [
        'IPC::AsyncReplyID',
        'WebCore::AgentClusterIdentifier',
        'WebCore::AttributedStringTextListID',
        'WebCore::AttributedStringTextTableBlockID',
        'WebCore::AttributedStringTextTableID',
        'WebCore::BackForwardFrameItemIdentifierID',
        'WebCore::BackForwardItemIdentifierID',
        'WebCore::BackgroundFetchRecordIdentifier',
        'WebCore::BrowsingContextGroupIdentifier',
        'WebCore::DOMCacheIdentifierID',
        'WebCore::DebuggerPauseSessionIdentifier',
        'WebCore::DictationContext',
        'WebCore::NodeIdentifier',
        'WebCore::DeferredFetchIdentifier',
        'WebCore::FetchIdentifier',
        'WebCore::FileSystemHandleIdentifier',
        'WebCore::FileSystemSyncAccessHandleIdentifier',
        'WebCore::FileSystemWritableFileStreamIdentifier',
        'WebCore::FrameIdentifier',
        'WebCore::IDBIndexIdentifier',
        'WebCore::IDBObjectStoreIdentifier',
        'WebCore::ImageDecoderIdentifier',
        'WebCore::InbandGenericCueIdentifier',
        'WebCore::LayerHostingContextIdentifier',
        'WebCore::LibWebRTCSocketIdentifier',
        'WebCore::MediaKeySystemRequestIdentifier',
        'WebCore::MediaPlayerClientIdentifier',
        'WebCore::MediaPlayerIdentifier',
        'WebCore::MediaSessionGroupIdentifier',
        'WebCore::MediaSessionIdentifier',
        'WebCore::ModelPlayerIdentifier',
        'WebCore::MediaUniqueIdentifier',
        'WebCore::NavigationIdentifierID',
        'WebCore::OpaqueOriginIdentifier',
        'WebCore::PendingNavigateEventIdentifier',
        'WebCore::PageIdentifier',
        'WebCore::PlaceholderFrameIdentifier',
        'WebCore::PlatformLayerIdentifierID',
        'WebCore::PlaybackTargetClientContextID',
        'WebCore::NonSerializedDataIdentifier',
        'WebCore::PendingStreamIdentifier',
        'WebCore::PortIdentifier',
        'WebCore::ProcessIdentifier',
        'WebCore::PushSubscriptionIdentifier',
        'WebCore::RTCDataChannelLocalIdentifier',
        'WebCore::RealtimeMediaSourceIdentifier',
        'WebCore::RenderingResourceIdentifier',
        'WebCore::ResourceLoaderIdentifier',
        'WebCore::SWServerConnectionIdentifier',
        'WebCore::SamplesRendererTrackIdentifier',
        'WebCore::ScrollingNodeIdentifier',
        'WebCore::ScrollRequestIdentifier',
        'WebCore::ServiceWorkerIdentifier',
        'WebCore::ServiceWorkerJobIdentifier',
        'WebCore::ServiceWorkerRegistrationIdentifier',
        'WebCore::SharedWorkerIdentifier',
        'WebCore::SharedWorkerObjectIdentifierID',
        'WebCore::SleepDisablerIdentifier',
        'WebCore::SpeechRecognitionConnectionClientIdentifier',
        'WebCore::TextCheckingRequestIdentifier',
        'WebCore::TextManipulationItemIdentifier',
        'WebCore::TextManipulationTokenIdentifier',
        'WebCore::TimelineIdentifier',
        'WebCore::IDBDatabaseConnectionIdentifier',
        'WebCore::IDBResourceObjectIdentifier',
        'WebCore::UserGestureTokenIdentifierID',
        'WebCore::UserMediaRequestIdentifier',
        'WebCore::WebLockIdentifierID',
        'WebCore::WebProcessJSHandleIdentifier',
        'WebCore::WebSocketIdentifier',
        'WebCore::WebTransportSendGroupIdentifier',
        'WebCore::WebTransportStreamIdentifier',
        'WebCore::WindowIdentifier',
        'WebCore::XRHitTestSourceIdentifier',
        'WebKit::AudioMediaStreamTrackRendererInternalUnitIdentifier',
        'WebKit::AuthenticationChallengeIdentifier',
        'WebKit::ContextMenuForDragRequestIdentifier',
        'WebKit::WebModelIdentifier',
        'WebKit::DataTaskIdentifier',
        'WebKit::DisplayLinkObserverID',
        'WebKit::DownloadID',
        'WebKit::DrawingAreaIdentifier',
        'WebKit::GeolocationIdentifier',
        'WebKit::GPUProcessConnectionIdentifier',
        'WebKit::ImageBufferSetIdentifier',
        'WebKit::RemoteGraphicsContextGLIdentifier',
        'WebKit::IPCConnectionTesterIdentifier',
        'WebKit::IPCStreamTesterIdentifier',
        'WebKit::JSObjectID',
        'WebKit::LegacyCustomProtocolID',
        'WebKit::LibWebRTCResolverIdentifier',
        'WebKit::LogStreamIdentifier',
        'WebKit::MarkSurfacesAsVolatileRequestIdentifier',
        'WebKit::MessageBatchIdentifier',
        'WebKit::NetworkResourceLoadIdentifier',
        'WebKit::NonProcessQualifiedContentWorldIdentifier',
        'WebKit::NonProcessQualifiedRealmIdentifier',
        'WebKit::PDFPluginIdentifier',
        'WebKit::PageGroupIdentifier',
        'WebKit::PolicyListenerIdentifier',
        'WebKit::QuotaIncreaseRequestIdentifier',
        'WebKit::RemoteAudioDestinationIdentifier',
        'WebKit::RemoteAudioHardwareListenerIdentifier',
        'WebKit::RemoteAudioVideoRendererIdentifier',
        'WebKit::RemoteCDMIdentifier',
        'WebKit::RemoteCDMInstanceIdentifier',
        'WebKit::RemoteCDMInstanceSessionIdentifier',
        'WebKit::RemoteGraphicsContextIdentifier',
        'WebKit::RemoteGPUIdentifier',
        'WebKit::RemoteGradientIdentifier',
        'WebKit::RemoteFreeformGradientIdentifier',
        'WebKit::RemoteMeshGradientIdentifier',
        'WebKit::RemoteDisplayListIdentifier',
        'WebKit::RemoteDisplayListRecorderIdentifier',
        'WebKit::RemoteLegacyCDMIdentifier',
        'WebKit::RemoteLegacyCDMSessionIdentifier',
        'WebKit::RemoteMediaResourceIdentifier',
        'WebKit::RemoteMediaResourceLoaderIdentifier',
        'WebKit::RemotePathImplIdentifier',
        'WebKit::RemoteRemoteCommandListenerIdentifier',
        'WebKit::RemoteSerializedImageBufferIdentifier',
        'WebKit::RemoteSnapshotRecorderIdentifier',
        'WebKit::RemoteVideoFrameIdentifier',
        'WebKit::RemoteRenderingBackendIdentifier',
        'WebKit::RendererBufferIdentifier',
        'WebKit::RenderingUpdateID',
        'WebKit::RetrieveRecordResponseBodyCallbackIdentifier',
        'WebKit::SampleBufferDisplayLayerIdentifier',
        'WebKit::ScriptMessageHandlerIdentifier',
        'WebKit::ShapeDetectionIdentifier',
        'WebKit::StorageAreaIdentifier',
        'WebKit::StorageAreaImplIdentifier',
        'WebKit::StorageAreaMapIdentifier',
        'WebKit::StorageNamespaceIdentifier',
        'WebKit::TabCaptureWindowConsumerIdentifier',
        'WebKit::TabCaptureWindowIdentifier',
        'WebKit::TapIdentifier',
        'WebKit::TextCheckerRequestID',
        'WebKit::UserContentControllerIdentifier',
        'WebKit::UserScriptIdentifier',
        'WebKit::UserStyleSheetIdentifier',
        'WebKit::VideoDecoderIdentifier',
        'WebKit::VideoEncoderIdentifier',
        'WebKit::VisitedLinkTableIdentifier',
        'WebKit::WebExtensionContextIdentifier',
        'WebKit::WebExtensionControllerIdentifier',
        'WebKit::WebExtensionFrameIdentifier',
        'WebKit::WebExtensionPortChannelIdentifier',
        'WebKit::WebExtensionTabIdentifier',
        'WebKit::WebExtensionWindowIdentifier',
        'WebKit::WebGPUAdapterIdentifier',
        'WebKit::WebGPUBindGroupIdentifier',
        'WebKit::WebGPUBindGroupLayoutIdentifier',
        'WebKit::WebGPUBufferIdentifier',
        'WebKit::WebGPUCommandBufferIdentifier',
        'WebKit::WebGPUCommandEncoderIdentifier',
        'WebKit::WebGPUCompositorIntegrationIdentifier',
        'WebKit::WebGPUComputePassEncoderIdentifier',
        'WebKit::WebGPUComputePipelineIdentifier',
        'WebKit::WebGPUDeviceIdentifier',
        'WebKit::WebGPUExternalTextureIdentifier',
        'WebKit::WebGPUIdentifier',
        'WebKit::WebGPUPipelineLayoutIdentifier',
        'WebKit::WebGPUPresentationContextIdentifier',
        'WebKit::WebGPUQuerySetIdentifier',
        'WebKit::WebGPUQueueIdentifier',
        'WebKit::WebGPURenderBundleEncoderIdentifier',
        'WebKit::WebGPURenderBundleIdentifier',
        'WebKit::WebGPURenderPassEncoderIdentifier',
        'WebKit::WebGPURenderPipelineIdentifier',
        'WebKit::WebGPUSamplerIdentifier',
        'WebKit::WebGPUShaderModuleIdentifier',
        'WebKit::WebGPUTextureIdentifier',
        'WebKit::WebGPUTextureViewIdentifier',
        'WebKit::WebGPUXRBindingIdentifier',
        'WebKit::WebGPUXRProjectionLayerIdentifier',
        'WebKit::WebGPUXRSubImageIdentifier',
        'WebKit::WebGPUXRViewIdentifier',
        'WebKit::WebPageProxyIdentifier',
        'WebKit::WebTransportSessionIdentifier',
        'WebKit::WebURLSchemeHandlerIdentifier',
        'WebKit::WebUndoStepID',
        'WebKit::XRDeviceIdentifier',
    ]


def types_that_cannot_be_forward_declared():
    return frozenset([
        'CVPixelBufferRef',
        'GCGLint',
        'GenericPromise::Result',
        'IPC::AsyncReplyID',
        'IPC::FontReference',
        'IPC::Semaphore',
        'IPC::Signal',
        'Inspector::ExtensionAppearance',
        'Inspector::ExtensionTabID',
        'Inspector::FrameResource',
        'Inspector::FrameResourceData',
        'Inspector::InitiatorCallFrame',
        'Inspector::InitiatorData',
        'Inspector::InspectorURLPattern',
        'Inspector::InterceptPattern',
        'Inspector::NetworkInterceptOwner',
        'Inspector::NetworkInterception',
        'Inspector::NetworkInterceptionAction',
        'Inspector::NetworkInterceptionErrorType',
        'Inspector::NetworkInterceptionPhase',
        'Inspector::NetworkInterceptionResolution',
        'Inspector::RequestExtras',
        'Inspector::ResourceType',
        'Inspector::SearchMatch',
        'Inspector::SearchResult',
        'MachSendRight',
        'MediaTime',
        'WebCore::NowPlayingCandidateState',
        'WebCore::NowPlayingInfo',
        'WebCore::NowPlayingSelectionState',
        'PlatformXR::AnchorIdentifier',
        'PlatformXR::CompositionLayerType',
        'PlatformXR::DeviceLayer',
        'PlatformXR::ReferenceSpaceType',
        'PlatformXR::HitTestOptions',
        'PlatformXR::HitTestSource',
        'PlatformXR::LayerHandle',
        'PlatformXR::LayerLayout',
        'PlatformXR::Pose',
        'PlatformXR::LayerUpdateMode',
        'PlatformXR::SessionFeature',
        'PlatformXR::SessionMode',
        'PlatformXR::TransientInputHitTestOptions',
        'PlatformXR::TransientInputHitTestSource',
        'PlatformXR::VisibilityState',
        'String',
        'WebCore::BackForwardFrameItemIdentifier',
        'WebCore::BackForwardItemIdentifier',
        'WebCore::ColorSpace',
        'WebCore::ControlStyle',
        'WebCore::DOMCacheIdentifier',
        'WebCore::DOMCacheEngine::CacheIdentifierOrError',
        'WebCore::DOMCacheEngine::RemoveCacheIdentifierOrError',
        'WebCore::DiagnosticLoggingDomain',
        'WebCore::DictationContext',
        'WebCore::DragApplicationFlags',
        'WebCore::DragEventTargetData',
        'WebCore::FetchOptionsDestination',
        'WebCore::FileSystemHandleGlobalIdentifier',
        'WebCore::FloatBoxExtent',
        'WebCore::GCGLExtension',
        'WebCore::GlyphBufferAdvance',
        'WebCore::GlyphBufferGlyph',
        'WebCore::GraphicsContextGL::ExternalImageSource',
        'WebCore::GraphicsContextGL::ExternalSyncSource',
        'WebCore::GraphicsContextGLAttributes',
        'WebCore::GraphicsStyle',
        'WebCore::HostingContext',
        'WebCore::IDBKeyPath',
        'WebCore::IntDegrees',
        'WebCore::InteractiveModelElementHitTestResult',
        'WebCore::IndexIDToIndexKeyMap',
        'WebCore::JSHandleIdentifier',
        'WebCore::MediaAccessDenialReason',
        'WebCore::MediaPlayerPitchCorrectionAlgorithm',
        'WebCore::MediaSessionRestriction',
        'WebCore::MediaSessionRestrictions',
        'WebCore::ModalContainerControlType',
        'WebCore::NativeImageReference',
        'WebCore::NavigationIdentifier',
        'WebCore::NotificationPayload',
        'WebCore::PathArc',
        'WebCore::PathArcColorThickness',
        'WebCore::PathClosedArc',
        'WebCore::PathDataBezierCurve',
        'WebCore::PathDataLine',
        'WebCore::PathDataLineColorThickness',
        'WebCore::PathDataQuadCurve',
        'WebCore::PatternParameters',
        'WebCore::ImageBufferTransferIdentifier',
        'WebCore::PlaceholderFrameIdentifier',
        'WebCore::PlatformLayerIdentifier',
        'WebCore::PlatformMediaError',
        'WebCore::PlaybackTargetClientContextIdentifier',
        'WebCore::PointerID',
        'WebCore::QualifiedMediaSessionIdentifier',
        'WebCore::QualifiedPageIdentifier',
        'WebCore::RTCDataChannelIdentifier',
        'WebCore::ReferrerPolicy',
        'WebCore::RenderingMode',
        'WebCore::RenderingPurpose',
        'WebCore::SandboxFlags',
        'WebCore::ScriptExecutionContextIdentifier',
        'WebCore::ScopedResourceLoaderIdentifier',
        'WebCore::ScrollingNodeID',
        'WebCore::ServiceWorkerOrClientData',
        'WebCore::ServiceWorkerOrClientIdentifier',
        'WebCore::SharedStringHash',
        'WebCore::SharedWorkerObjectIdentifier',
        'WebCore::SourceBufferAppendMode',
        'WebCore::StorageType',
        'WebCore::TextDrawingModeFlags',
        'WebCore::TrackID',
        'WebCore::TransferredMessagePort',
        'WebCore::UnvalidatedDigitalCredentialRequest',
        'WebCore::UserGestureTokenIdentifier',
        'WebCore::WebLockIdentifier',
        'WebKit::ActivityStateChangeID',
        'WebKit::ContentWorldIdentifier',
        'WebKit::DisplayLinkObserverID',
        'WebKit::DragOperationResult',
        'WebKit::EditorStateIdentifier',
        'WebCore::FileSystemHandleInfo',
        'WebKit::FileSystemStorageError',
        'WebKit::FileSystemSyncAccessHandleInfo',
        'WebKit::FocusedElementInformation',
        'WebKit::GPUProcessConnectionInfo',
        'WebKit::IPCTesterChoice',
        'WebKit::IPCTesterColor',
        'WebKit::IPCTesterVariant',
        'WebKit::ImageBufferSetIdentifier',
        'WebKit::ImmersiveElementDetails',
        'WebKit::JSHandleInfo',
        'WebKit::LayerHostingContextID',
        'WebKit::LegacyCustomProtocolID',
        'WebKit::PlaybackSessionContextIdentifier',
        'WebKit::RealmIdentifier',
        'WebKit::RemoteMediaResourceLoaderIdentifier',
        'WebKit::RemoteNativeImageReadReference',
        'WebKit::RemoteNativeImageReference',
        'WebKit::RemoteNativeImageWriteReference',
        'WebKit::RemoteSnapshotIdentifier',
        'WebKit::RemoteVideoFrameReadReference',
        'WebKit::RemoteVideoFrameReference',
        'WebKit::RemoteVideoFrameWriteReference',
        'WebKit::RendererBufferIdentifier',
        'WebKit::RenderingUpdateID',
        'WebKit::TextCheckerRequestID',
        'WebKit::TransactionID',
        'WebKit::WCContentBufferIdentifier',
        'WebKit::WCLayerTreeHostIdentifier',
        'WebKit::WebExtensionActionClickBehavior',
        'WebKit::WebExtensionBookmarkChanges',
        'WebKit::WebExtensionBookmarkParameters',
        'WebKit::WebExtensionCommandParameters',
        'WebKit::WebExtensionContentWorldType',
        'WebKit::WebExtensionDataType',
        'WebKit::WebExtensionEventListenerType',
        'WebKit::WebExtensionFrameParameters',
        'WebKit::WebExtensionMenuItemContextParameters',
        'WebKit::WebExtensionMenuItemParameters',
        'WebKit::WebExtensionRegisteredScriptParameters',
        'WebKit::WebExtensionScriptInjectionParameters',
        'WebKit::WebExtensionScriptInjectionResultParameters',
        'WebKit::WebExtensionSidebarSide',
        'WebKit::WebExtensionStorageAccessLevel',
        'WebKit::WebExtensionTabParameters',
        'WebKit::WebExtensionTabQueryParameters',
        'WebKit::WebExtensionWindowParameters',
        'WebKit::WebTransportSessionIdentifier',
        'WebKit::WebUndoStepID',
        'WebKit::XRDeviceIdentifier',
        'WTF::SystemMemoryPressureStatus',
    ] + types_that_must_be_moved())


def conditions_for_header(header):
    conditions = {
        '"AvailableInputDevices.h"': ["PLATFORM(GTK)", "PLATFORM(WPE)"],
        '"CoreIPCAuditToken.h"': ["HAVE(AUDIT_TOKEN)"],
        '"DataDetectionResult.h"': ["PLATFORM(COCOA)"],
        '"DynamicViewportSizeUpdate.h"': ["PLATFORM(IOS_FAMILY)"],
        '"RendererBufferFormat.h"': ["PLATFORM(GTK)", "PLATFORM(WPE)"],
        '"RendererBufferIdentifier.h"': ["PLATFORM(GTK)", "PLATFORM(WPE)"],
        '"GestureTypes.h"': ["PLATFORM(COCOA)"],
        '"InputMethodState.h"': ["PLATFORM(GTK)", "PLATFORM(WPE)"],
        '"MediaPlaybackTargetContextSerialized.h"': ["ENABLE(WIRELESS_PLAYBACK_TARGET)"],
        '"MediaPlayerPrivateRemote.h"': ["ENABLE(GPU_PROCESS) && ENABLE(VIDEO)"],
        '"RemoteAudioSessionIdentifier.h"': ["ENABLE(GPU_PROCESS) && USE(AUDIO_SESSION)"],
        '"RemoteAudioVideoRendererIdentifier.h"': ["ENABLE(VIDEO)"],
        '"RemoteCDMIdentifier.h"': ["ENABLE(GPU_PROCESS) && ENABLE(ENCRYPTED_MEDIA)"],
        '"RemoteCDMInstanceIdentifier.h"': ["ENABLE(GPU_PROCESS) && ENABLE(ENCRYPTED_MEDIA)"],
        '"RemoteCDMInstanceSessionIdentifier.h"': ["ENABLE(GPU_PROCESS) && ENABLE(ENCRYPTED_MEDIA)"],
        '"RemoteLegacyCDMIdentifier.h"': ["ENABLE(GPU_PROCESS) && ENABLE(LEGACY_ENCRYPTED_MEDIA)"],
        '"RemoteLegacyCDMSessionIdentifier.h"': ["ENABLE(GPU_PROCESS) && ENABLE(LEGACY_ENCRYPTED_MEDIA)"],
        '"RemoteMediaResourceLoaderIdentifier.h"': ["ENABLE(GPU_PROCESS) && ENABLE(VIDEO)"],
        '"RevealItem.h"': ["ENABLE(REVEAL)"],
        '"SoupCookiePersistentStorageType.h"': ["USE(SOUP)"],
        '"SharedCARingBuffer.h"': ["PLATFORM(COCOA)"],
        '"UserMessage.h"': ["USE(GLIB)"],
        '"WCContentBufferIdentifier.h"': ["USE(GRAPHICS_LAYER_WC)"],
        '"WCLayerTreeHostIdentifier.h"': ["USE(GRAPHICS_LAYER_WC)"],
        '<WebCore/AttributedString.h>': ["PLATFORM(COCOA)", ],
        '<WebCore/CVUtilities.h>': ["PLATFORM(COCOA)", ],
        '<WebCore/CurlProxySettings.h>': ["USE(CURL)"],
        '<WebCore/DMABufBufferAttributes.h>': ["PLATFORM(GTK)", "PLATFORM(WPE)"],
        '<WebCore/DataDetectorType.h>': ["ENABLE(DATA_DETECTION)"],
        '<WebCore/DynamicContentScalingDisplayList.h>': ["ENABLE(RE_DYNAMIC_CONTENT_SCALING)"],
        '<WebCore/ImageUtilities.h>': ["PLATFORM(COCOA)"],
        '<WebCore/MediaPlaybackTarget.h>': ["ENABLE(WIRELESS_PLAYBACK_TARGET)"],
        '<WebCore/ModelPlayerIdentifier.h>': ["ENABLE(MODEL_PROCESS)"],
        '<WebCore/PlaybackTargetClientContextIdentifier.h>': ["ENABLE(WIRELESS_PLAYBACK_TARGET)"],
        '<WebCore/SoupNetworkProxySettings.h>': ["USE(SOUP)"],
        '<WebCore/SelectionData.h>': ["PLATFORM(GTK)", "PLATFORM(WPE)"],
        '<WebCore/TimelineIdentifier.h>': ["ENABLE(THREADED_ANIMATIONS)"],
        '<WebCore/VideoFrameCV.h>': ["PLATFORM(COCOA)", ],
    }
    if not header in conditions:
        return None
    return conditions[header]


def forward_declarations_and_headers(receiver):
    types_by_namespace = collections.defaultdict(set)

    headers = set([
        '"ArgumentCoders.h"',
        '"Connection.h"',
        '"MessageNames.h"',
        '<wtf/Forward.h>',
        '<wtf/RuntimeApplicationChecks.h>',
        '<wtf/ThreadSafeRefCounted.h>',
    ])

    if (receiver.swift_receiver or receiver.swift_receiver_build_enabled_by) and receiver.has_attribute(STREAM_ATTRIBUTE):
        headers.add('"StreamMessageReceiver.h"')

    non_template_wtf_types = frozenset([
        'MachSendRight',
        'MediaType',
        'String',
        'StringImpl',
    ])

    no_forward_declaration_types = types_that_cannot_be_forward_declared()
    for parameter in receiver.iterparameters():
        kind = parameter.kind
        type = parameter.type

        # The message class deals in the wrapped type, so forward declare that; the
        # wrapper's own header is still needed for the Arguments tuple.
        unwrapped_type = unwrap_untrusted(type)
        if unwrapped_type:
            headers.update(headers_for_type(type))
            type = unwrapped_type

        if type in borrowed_argument_types:
            headers.add(borrowed_argument_types[type][2])

        if type.startswith('std::optional<') and type.endswith('>'):
            type = type[14: len(type) - 1]

        if type.find('<') != -1 or type in no_forward_declaration_types:
            # Don't forward declare class templates.
            headers.update(headers_for_type(type))
            continue

        split = type.split('::')

        # Handle WTF types even if the WTF:: prefix is not given
        if split[0] in non_template_wtf_types:
            split.insert(0, 'WTF')

        if len(split) == 2:
            namespace = split[0]
            inner_type = split[1]
            types_by_namespace[namespace].add((kind, inner_type))
        elif len(split) > 2:
            # We probably have a nested struct, which means we can't forward declare it.
            # Include its header instead.
            headers.update(headers_for_type(type))

    forward_declarations = '\n'.join([forward_declarations_for_namespace(namespace, types) for (namespace, types) in sorted(types_by_namespace.items())])

    header_includes = []
    for header in sorted(headers):
        conditions = conditions_for_header(header)
        if conditions and not None in conditions:
            header_include = '#if %s\n' % ' || '.join(sorted(set(conditions)))
            header_include += '#include %s\n' % header
            header_include += '#endif\n'
            header_includes.append(header_include)
        else:
            header_includes.append('#include %s\n' % header)

    result = header_includes
    result.append('\n')
    result += forward_declarations

    def append_extra_swift_forward_declarations(result):
        swift_extra_types_by_namespace = collections.defaultdict(set)
        class_name = receiver.name
        weak_ref_class = class_name + 'WeakRef'
        forwarder_class = receiver.name + 'MessageForwarder'
        handler_namespace_name = 'WebKit'  # hard coded for now
        swift_extra_types_by_namespace[handler_namespace_name].add(('class', weak_ref_class))
        swift_extra_types_by_namespace[handler_namespace_name].add(('class', class_name))
        swift_extra_types_by_namespace[handler_namespace_name].add(('class', forwarder_class))
        result += '\n'.join([forward_declarations_for_namespace(namespace, types) for (namespace, types) in sorted(swift_extra_types_by_namespace.items())])

    if_swift_enabled(receiver, result, append_extra_swift_forward_declarations, None)
    result.append('\n')

    return result


def message_to_completion_handler_using_declaration(receiver, message):
    completion_handler_name = message.name + 'CompletionHandler'
    return 'using %s = WTF::RefCountable<Messages::%s::%s::Reply>;' % (completion_handler_name, receiver.name, message.name)


# Messages whose Swift handlers reply through a C++ completion handler. A message that takes Swift
# types encodes its reply itself.
def messages_with_completion_handlers(receiver):
    return [x for x in receiver.messages if x.reply_parameters is not None and not receiver.takes_swift_types(x)]


def messages_with_distinct_reply_types(receiver):
    seen = set()
    result = []
    for message in messages_with_completion_handlers(receiver):
        key = tuple(parameter.type for parameter in message.reply_parameters)
        if key in seen:
            continue
        seen.add(key)
        result.append(message)
    return result


def message_to_complete_with_default_reply_declaration(receiver, message):
    return 'void completeWithDefaultReply(%sCompletionHandler&);' % message.name


def message_to_complete_with_default_reply_definition(receiver, message):
    return '\n'.join([
        'void completeWithDefaultReply(%sCompletionHandler& completionHandler)' % message.name,
        '{',
        '    IPC::Connection::cancelReply<Messages::%s::%s>(*completionHandler);' % (receiver.name, message.name),
        '}',
    ])


# The C++ type of a message's reply if it is a single primitive, which Swift passes through complete().
def swift_primitive_reply_type(message):
    reply_parameters = message.reply_parameters or []
    if len(reply_parameters) != 1:
        return None
    cpp_type = _strip_cpp_type_decorations(reply_parameters[0].type)
    return cpp_type if _swift_primitive_type_name(cpp_type) else None


def messages_with_distinct_primitive_reply_types(receiver):
    return [x for x in messages_with_distinct_reply_types(receiver) if swift_primitive_reply_type(x)]


def message_to_complete_declaration(receiver, message):
    return 'void complete(%sCompletionHandler&, %s);' % (message.name, swift_primitive_reply_type(message))


def message_to_complete_definition(receiver, message):
    return '\n'.join([
        'void complete(%sCompletionHandler& completionHandler, %s reply)' % (message.name, swift_primitive_reply_type(message)),
        '{',
        '    (*completionHandler)(reply);',
        '}',
    ])


def generate_messages_header(receiver):
    result = []

    result.append(_license_header)
    result.append('\n')
    result.append('#pragma once\n')
    result.append('\n')

    if receiver.condition:
        result.append('#include <wtf/Platform.h>\n')
        result.append('#if %s\n\n' % receiver.condition)

    result += forward_declarations_and_headers(receiver)

    def append_message_forwarder_class_for_swift(result):
        class_name = receiver.name
        weak_ref_class = class_name + 'WeakRef'
        handler_namespace = 'WebKit'  # hard-coded for now
        forwarder_class = receiver.name + 'MessageForwarder'
        ref_forwarder_class = 'Ref' + forwarder_class

        sync_messages = []
        for message in receiver.messages:
            if message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
                sync_messages.append(message)

        result.append('namespace ' + handler_namespace + ' {\n\n')
        is_stream = receiver.has_attribute(STREAM_ATTRIBUTE)
        if is_stream:
            result.append('class ' + forwarder_class + ' final : public IPC::StreamMessageReceiver {\n')
        else:
            result.append('class ' + forwarder_class + ': public RefCounted<' + forwarder_class + '>, public IPC::MessageReceiver {\n')
        result.append('public:\n')
        result.append('    static Ref<' + forwarder_class + '> createFromWeak(' + handler_namespace + '::' + weak_ref_class + '* WTF_NONNULL handler)\n')
        result.append('    {\n')
        result.append('        return adoptRef(*new ' + forwarder_class + '(handler));\n')
        result.append('    }\n')
        result.append('    ~' + forwarder_class + '();\n')
        if is_stream:
            result.append('    void didReceiveStreamMessage(IPC::StreamServerConnection&, IPC::Decoder&) final;\n')
        else:
            result.append('    void didReceiveMessage(IPC::Connection&, IPC::Decoder&);\n')
        if not is_stream and (sync_messages or receiver.has_attribute(WANTS_DISPATCH_MESSAGE_ATTRIBUTE)):
            result.append('    void didReceiveSyncMessage(IPC::Connection&, IPC::Decoder&, UniqueRef<IPC::Encoder>&);\n')
        if is_stream:
            result.append('    void ref() const { StreamMessageReceiver::ref(); }\n')
            result.append('    void deref() const { StreamMessageReceiver::deref(); }\n')
        else:
            result.append('    void ref() const final { RefCounted::ref(); }\n')
            result.append('    void deref() const final { RefCounted::deref(); }\n')
        result.append('private:\n')
        result.append('    ' + forwarder_class + '(' + handler_namespace + '::' + weak_ref_class + '* WTF_NONNULL);\n')
        result.append('    std::unique_ptr<' + handler_namespace + '::' + class_name + '> getMessageTarget();\n')
        result.append('    std::unique_ptr<' + handler_namespace + '::' + weak_ref_class + '> m_handler;\n')
        result.append('} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(.ref, .deref);\n\n')
        result.append('}\n')
        result.append('\n')
        result.append('using %s = Ref<WebKit::%s>;\n' % (ref_forwarder_class, forwarder_class))
        result.append('\n')
    if_swift_enabled(receiver, result, append_message_forwarder_class_for_swift, None)

    def append_swift_type_aliases(result):
        aliases = swift_type_aliases(receiver)
        for namespace in sorted(aliases):
            result.append('namespace %s {\n' % namespace)
            for alias in sorted(aliases[namespace]):
                result.append('using %s = %s;\n' % (alias, aliases[namespace][alias]))
            result.append('}\n')
            result.append('\n')
    if swift_type_aliases(receiver):
        if_swift_enabled(receiver, result, append_swift_type_aliases, None)

    result.append('namespace Messages {\nnamespace %s {\n' % receiver.name)
    result.append('\n')
    result.append('static inline IPC::ReceiverName messageReceiverName()\n')
    result.append('{\n')
    if (receiver.receiver_dispatched_to):
        result.append('#if ASSERT_ENABLED\n')
        result.append('    static std::once_flag onceFlag;\n')
        result.append('    std::call_once(\n')
        result.append('        onceFlag,\n')
        result.append('        [&] {\n')
        result += generate_dispatched_for_x(receiver.receiver_dispatched_to, spacing='            ')
        result.append('        }\n')
        result.append('    );\n')
        result.append('#endif\n')
    result.append('    return IPC::ReceiverName::%s;\n' % receiver.name)
    result.append('}\n')
    result.append('\n')
    result.append('\n'.join([message_to_struct_declaration(receiver, x) for x in receiver.messages]))
    result.append('\n')
    result.append('} // namespace %s\n} // namespace Messages\n' % receiver.name)

    def append_completion_handler_types_for_swift(result):
        reply_messages = messages_with_completion_handlers(receiver)
        result.append('\n')
        result.append('namespace CompletionHandlers {\nnamespace %s {\n' % receiver.name)
        result.append('\n'.join([message_to_completion_handler_using_declaration(receiver, x) for x in reply_messages]))
        result.append('\n')
        if reply_messages:
            result.append('\n')
            result.append('\n\n'.join([message_to_complete_with_default_reply_declaration(receiver, x) for x in messages_with_distinct_reply_types(receiver)]))
            result.append('\n')
            for message in messages_with_distinct_primitive_reply_types(receiver):
                result.append('\n%s\n' % message_to_complete_declaration(receiver, message))
        result.append('} // namespace %s\n} // namespace CompletionHandlers\n' % receiver.name)
        result.append('\n')
    if_swift_enabled(receiver, result, append_completion_handler_types_for_swift, None)

    if receiver.condition:
        result.append('\n#endif // %s\n' % receiver.condition)

    return ''.join(result)


_SWIFT_WRAPPER_TEMPLATES = ('Ref', 'RefPtr', 'Vector')


class UnmappableSwiftType(Exception):
    pass


# The Swift spelling of a builtin_types entry, derived rather than tabulated. Entries that are not
# primitives at all (WebCore::TrackID) fall through to the namespaced rule.
def _swift_primitive_type_name(cpp_type):
    if cpp_type not in builtin_types:
        return None
    if cpp_type == 'size_t':
        return 'Int'
    if cpp_type in ('bool', 'float', 'double'):
        return cpp_type.capitalize()
    match = re.match(r'^(u?)int(\d+)_t$', cpp_type)
    return '%sInt%s' % ('U' if match.group(1) else '', match.group(2)) if match else None


def _strip_cpp_type_decorations(cpp_type):
    return re.sub(r'^(?:const\s+|struct\s+|class\s+|enum\s+)+', '', cpp_type.strip()).rstrip('&').strip()


def swift_type_name(cpp_type):
    cpp_type = _strip_cpp_type_decorations(cpp_type)

    primitive = _swift_primitive_type_name(cpp_type)
    if primitive:
        return primitive

    match = re.match(r'^(%s)<(.+)>$' % '|'.join(_SWIFT_WRAPPER_TEMPLATES), cpp_type)
    if match:
        # Ref<WebKit::FrameState> -> WebKit.RefFrameState, matching the alias declared for Swift.
        inner_name = swift_type_name(match.group(2))
        if '.' not in inner_name:
            raise UnmappableSwiftType("Cannot derive the Swift name of '%s': '%s' has no namespace to "
                                      "hang the alias off." % (cpp_type, match.group(2)))
        namespace, inner = inner_name.rsplit('.', 1)
        return '%s.%s%s' % (namespace, match.group(1), inner)

    match = re.match(r'^([A-Za-z_][A-Za-z_0-9]*)::([A-Za-z_][A-Za-z_0-9]*)$', cpp_type)
    if match:
        return '%s.%s' % (match.group(1), match.group(2))

    # .messages.in namespaces everything except WTF, which it writes unqualified: String, URL,
    # Seconds and so on. A non-WTF unqualified typedef would produce a Swift compile error naming
    # the type, rather than anything silent.
    if re.match(r'^[A-Za-z_][A-Za-z_0-9]*$', cpp_type):
        return 'WTF.%s' % cpp_type

    raise UnmappableSwiftType(
        "Cannot derive the Swift name of '%s'. Either give it an alias following the existing "
        "convention (Ref<NS::T> as NS::RefT) or teach swift_type_name() about it." % cpp_type)


def _cpp_type_with_qualified_templates(cpp_type):
    cpp_type = _strip_cpp_type_decorations(cpp_type)
    match = re.match(r'^(%s)<(.+)>$' % '|'.join(_SWIFT_WRAPPER_TEMPLATES), cpp_type)
    if match:
        return 'WTF::%s<%s>' % (match.group(1), _cpp_type_with_qualified_templates(match.group(2)))
    return cpp_type


# Swift cannot spell Ref<WebKit::FrameState>, so it names an alias instead. Emit the aliases the
# generated Swift needs rather than expecting them to be declared - and kept in step - by hand.
def swift_type_alias(cpp_type):
    cpp_type = _strip_cpp_type_decorations(cpp_type)
    if not re.match(r'^(%s)<' % '|'.join(_SWIFT_WRAPPER_TEMPLATES), cpp_type):
        return None
    try:
        namespace, alias = swift_type_name(cpp_type).split('.', 1)
    except UnmappableSwiftType:
        return None
    return (namespace, alias, _cpp_type_with_qualified_templates(cpp_type))


def swift_type_aliases(receiver):
    aliases = {}
    for message in receiver.messages:
        if message.is_async_reply or receiver.takes_swift_types(message):
            continue
        for parameter in list(message.parameters) + list(message.reply_parameters or []):
            alias = swift_type_alias(parameter.type)
            if alias:
                aliases.setdefault(alias[0], {})[alias[1]] = alias[2]
    return aliases


# The generated trampoline that catches a failed message check on behalf of a throwing Swift handler.
# It lives on <Receiver>WeakRef because Swift does not export extension members to C++ and a
# generator cannot add members to the hand-written receiver class.
def swift_trampoline_function(receiver, message):
    return '%sWeakRef::dispatch%s' % (receiver.name, message.name)


# The object the generated C++ dispatches through, and the function it calls on it.
def swift_dispatch_target_and_function(receiver, message):
    if generates_swift_trampoline(receiver, message):
        return ('m_handler.get()', swift_trampoline_function(receiver, message))
    return ('target.get()', handler_function(receiver, message))


# How a Swift handler's return value is handed to the C++ completion handler. C++ reply types are
# moved into the handler. A primitive reply goes through complete(), whose parameter is spelled with
# the reply's typedef: Swift maps uint64_t to UInt64 by name, but the completion handler itself is a
# template instantiation, whose parameter has the canonical type, and that is unsigned long (UInt)
# on Linux but unsigned long long (UInt64) on Darwin.
def swift_reply_completion_call(receiver, message, reply_variable):
    reply_parameters = message.reply_parameters or []
    if not reply_parameters:
        return 'completionHandler.pointee()'
    if len(reply_parameters) > 1:
        raise UnmappableSwiftType("Cannot derive a Swift reply for '%s': multi-value replies would need "
                                  "a tuple return, which is not implemented." % message.name)
    if swift_primitive_reply_type(message):
        return 'CompletionHandlers.%s.complete(completionHandler, %s)' % (receiver.name, reply_variable)
    return 'completionHandler.pointee(consuming: %s)' % reply_variable


# How the Invocation of a message that takes Swift types encodes the handler's return value: the value
# itself for a single reply, or each element of the tuple returned for several.
def swift_reply_encoding_statements(message, reply_variable, encoder):
    reply_parameters = message.reply_parameters or []
    if len(reply_parameters) == 1:
        return ['%s.encode(%s, to: %s)' % (swift_types.swift_coder(reply_parameters[0].type), reply_variable, encoder)]
    return ['%s.encode(%s.%d, to: %s)' % (swift_types.swift_coder(parameter.type), reply_variable, index, encoder) for index, parameter in enumerate(reply_parameters)]


def generates_swift_trampoline(receiver, message):
    return bool(receiver.swift_receiver or receiver.swift_receiver_build_enabled_by) and not message.is_async_reply


# The HandleMessage.h function that dispatches a message whose Swift receiver decodes the arguments.
def swift_types_dispatch_function(message):
    if message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
        return 'handleSwiftMessageSynchronous'
    if message.reply_parameters is not None:
        return 'handleSwiftMessageAsync'
    return 'handleSwiftMessage'


def handler_function_name(message):
    if message.name.startswith('URL'):
        return 'url' + message.name[3:]
    if message.name.startswith('GPU'):
        return 'gpu' + message.name[3:]
    return message.name[0].lower() + message.name[1:]


def handler_function(receiver, message):
    if message.name.startswith('URL') or message.name.startswith('GPU'):
        return '%s::%s' % (receiver.name, handler_function_name(message))
    return '%s::%s' % (receiver.receiver_name if receiver.receiver_name else receiver.name, handler_function_name(message))


# The prefixes that nameLower in Source/WTF/Scripts/GeneratePreferences.rb lowers whole. Its getter: case is not handled.
_PREFERENCE_NAME_ACRONYMS = ('VP', 'CSS', 'DOM', 'DNS', 'FTP', 'ICE', 'IPC', 'PDF', 'SVG', 'XSS', 'HTTP')


def shared_preference_name(preference):
    """The member of SharedPreferencesForWebProcess that an EnabledBy= preference names, as nameLower spells it."""
    for acronym in _PREFERENCE_NAME_ACRONYMS:
        if preference.startswith(acronym):
            return acronym.lower() + preference[len(acronym):]
    return preference[0].lower() + preference[1:]


def generate_enabled_by(receiver, enabled_by, enabled_by_conjunction):
    conjunction = ' %s ' % (enabled_by_conjunction or '&&')
    return conjunction.join(['sharedPreferences->' + shared_preference_name(preference) for preference in enabled_by])

def generate_runtime_enablement(receiver, message):
    if not message.enabled_by:
        return
    runtime_enablement = generate_enabled_by(receiver, message.enabled_by, message.enabled_by_conjunction)
    if len(message.enabled_by) > 1:
        return 'sharedPreferences && (%s)' % runtime_enablement
    return 'sharedPreferences && %s' % runtime_enablement


def async_message_statement(receiver, message):
    def append_with_dispatch_function_args_and_particular_target_name(receiver, result, pattern, target_name, dispatched_function):
        if receiver.has_attribute(NOT_USING_IPC_CONNECTION_ATTRIBUTE) and message.reply_parameters is not None and not message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
            dispatch_function_args = ['decoder', 'WTF::move(replyHandler)', target_name, '&%s' % dispatched_function]
        else:
            dispatch_function_args = ['decoder', target_name, '&%s' % dispatched_function]
        result.append(pattern % (', '.join(dispatch_function_args)))

    def append_with_dispatch_function_args(receiver, result):
        pattern = '        IPC::%s<Messages::%s::%s>(%s%%s);\n' % (dispatch_function, receiver.name, message.name, connection)
        swift_pattern = pattern
        if receiver.takes_swift_types(message):
            swift_pattern = '        IPC::%s<Messages::%s::%s>(%s%%s);\n' % (swift_types_dispatch_function(message), receiver.name, message.name, connection)
        swift_target, swift_function = swift_dispatch_target_and_function(receiver, message)
        if_swift_enabled(receiver, result, lambda x: append_with_dispatch_function_args_and_particular_target_name(receiver, x, swift_pattern, swift_target, swift_function), lambda x: append_with_dispatch_function_args_and_particular_target_name(receiver, x, pattern, 'this', handler_function(receiver, message)))

    dispatch_function = 'handleMessage'
    if message.reply_parameters is not None and not message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
        dispatch_function += 'Async'
    if message.has_attribute(CALL_WITH_REPLY_ID_ATTRIBUTE):
        dispatch_function += 'WithReplyID'
    if receiver.has_attribute(NOT_USING_IPC_CONNECTION_ATTRIBUTE):
        dispatch_function += 'WithoutUsingIPCConnection'

    connection = 'connection, '
    if receiver.has_attribute(NOT_USING_IPC_CONNECTION_ATTRIBUTE):
        connection = ''

    result = []
    message_runtime_enablement = True if message.enabled_by or message.enabled_by_exception else False
    receiver_runtime_enablement = True if receiver.receiver_enabled_by or receiver.receiver_enabled_by_exception else False
    receiver_dispatched_to_webcontent = True if receiver.receiver_dispatched_to == 'WebContent' else False
    if not message_runtime_enablement and not receiver_runtime_enablement and not receiver_dispatched_to_webcontent:
        return '#error "Receiver %s or message %s must be annotated with \'EnabledBy=[FeatureFlag]\' in messages.in file\n' % (receiver.name, message.name)

    runtime_enablement = generate_runtime_enablement(receiver, message)
    if runtime_enablement or message.validator:
        result.append('    if (decoder.messageName() == Messages::%s::%s::name()) {\n' % (receiver.name, message.name))
        if runtime_enablement:
            result.append('        if (!(%s)) {\n' % runtime_enablement)
            result.append('            RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled message endpoint", IPC::description(decoder.messageName()));\n')
            result.append('            decoder.markInvalid();\n')
            result.append('            return;\n')
            result.append('        }\n')
        if message.validator:
            result.append('        if (!%s(decoder)) {\n' % message.validator)
            result.append('            RELEASE_LOG_ERROR(IPC, "Message %s fails validation", IPC::description(decoder.messageName()));\n')
            result.append('            decoder.markInvalid();\n')
            result.append('            return;\n')
            result.append('        }\n')
        append_with_dispatch_function_args(receiver, result)
        result.append('        return;\n')
        result.append('    }\n')
    else:
        result.append('    if (decoder.messageName() == Messages::%s::%s::name()) {\n' % (receiver.name, message.name))
        append_with_dispatch_function_args(receiver, result)
        result.append('        return;\n')
        result.append('    }\n')
    return result


def sync_message_statement(receiver, message):
    dispatch_function = 'handleMessage'
    if message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
        dispatch_function += 'Synchronous'
    elif message.reply_parameters is not None:
        dispatch_function += 'Async'

    maybe_reply_encoder = ", *replyEncoder"
    if receiver.has_attribute(STREAM_ATTRIBUTE):
        maybe_reply_encoder = ''
    elif message.reply_parameters is not None:
        maybe_reply_encoder = ', replyEncoder'

    result = []
    message_runtime_enablement = True if message.enabled_by or message.enabled_by_exception else False
    receiver_runtime_enablement = True if receiver.receiver_enabled_by or receiver.receiver_enabled_by_exception else False
    receiver_dispatched_to_webcontent = True if receiver.receiver_dispatched_to == 'WebContent' else False
    if not message_runtime_enablement and not receiver_runtime_enablement and not receiver_dispatched_to_webcontent:
        return '#error "Receiver %s or message %s must be annotated with \'EnabledBy=[FeatureFlag]\' in messages.in file\n' % (receiver.name, message.name)

    runtime_enablement = generate_runtime_enablement(receiver, message)
    if runtime_enablement:
        result.append('    if (decoder.messageName() == Messages::%s::%s::name() && %s) {\n' % (receiver.name, message.name, runtime_enablement))
    else:
        result.append('    if (decoder.messageName() == Messages::%s::%s::name()) {\n' % (receiver.name, message.name))

    def append_call_with_target_name(result, dispatch_function, target_name, dispatched_function):
        result.append('        IPC::%s<Messages::%s::%s>(connection, decoder%s, %s, &%s);\n' % (dispatch_function, receiver.name, message.name, maybe_reply_encoder, target_name, dispatched_function))

    swift_dispatch_function = swift_types_dispatch_function(message) if receiver.takes_swift_types(message) else dispatch_function
    swift_target, swift_function = swift_dispatch_target_and_function(receiver, message)
    if_swift_enabled(receiver, result, lambda x: append_call_with_target_name(x, swift_dispatch_function, swift_target, swift_function), lambda x: append_call_with_target_name(x, dispatch_function, 'this', handler_function(receiver, message)), )
    result.append('        return;\n')
    result.append('    }\n')
    return result


def class_template_headers(template_string):
    template_string = template_string.strip()

    class_template_types = {
        'WebCore::RectEdges': {'headers': ['<WebCore/RectEdges.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'std::expected': {'headers': ['<expected>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'HashCountedSet': {'headers': ['<wtf/HashCountedSet.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'HashMap': {'headers': ['<wtf/HashMap.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'HashSet': {'headers': ['<wtf/HashSet.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'KeyValuePair': {'headers': ['<wtf/KeyValuePair.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'Markable': {'headers': ['<wtf/Markable.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'OptionSet': {'headers': ['<wtf/OptionSet.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'Vector': {'headers': ['<wtf/Vector.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'std::array': {'headers': ['<array>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'std::optional': {'headers': ['<optional>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'std::pair': {'headers': ['<utility>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'std::span': {'headers': ['<span>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'std::tuple': {'headers': ['<tuple>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'Variant': {'headers': ['<wtf/Variant.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'IPC::ArrayReferenceTuple': {'headers': ['"ArrayReferenceTuple.h"'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'IPC::Untrusted': {'headers': ['"Untrusted.h"'], 'argument_coder_headers': ['"Untrusted.h"']},
        'Ref': {'headers': ['<wtf/Ref.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'RefPtr': {'headers': ['<wtf/RefCounted.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'RetainPtr': {'headers': ['<wtf/RetainPtr.h>'], 'argument_coder_headers': []},
        'UniqueRef': {'headers': ['<wtf/UniqueRef.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'WebCore::ProcessQualified': {'headers': ['<WebCore/ProcessQualified.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'std::unique_ptr': {'headers': ['<memory>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
        'FixedVector': {'headers': ['<wtf/FixedVector.h>'], 'argument_coder_headers': ['"ArgumentCoders.h"']},
    }

    match = re.match('(?P<template_name>.+?)<(?P<parameter_string>.+)>', template_string)
    if not match:
        return {'header_infos': [], 'types': [template_string]}

    template_name = match.groupdict()['template_name']
    if template_name not in class_template_types:
        sys.stderr.write("Error: no class template type is defined for '%s'\n" % (template_string))
        sys.exit(1)

    header_infos = [class_template_types[template_name]]
    types = []

    for parameter in parser.split_parameters_string(match.groupdict()['parameter_string']):
        parameter_header_infos_and_types = class_template_headers(parameter)

        header_infos += parameter_header_infos_and_types['header_infos']
        types += parameter_header_infos_and_types['types']

    return {'header_infos': header_infos, 'types': types}


def argument_coder_headers_for_type(type):
    header_infos_and_types = class_template_headers(type)

    special_cases = {
        'IPC::Connection::Handle': '"Connection.h"',
        'IPC::Signal': '"IPCEvent.h"',
        'String': '"ArgumentCoders.h"',
        'WebKit::ScriptMessageHandlerHandle': '"WebScriptMessageHandler.h"',
    }

    headers = []
    for header_info in header_infos_and_types['header_infos']:
        headers += header_info['argument_coder_headers']

    for type in header_infos_and_types['types']:
        if type in special_cases:
            headers.append(special_cases[type])

    return headers


def headers_for_type(type, for_implementation_file=False):
    header_infos_and_types = class_template_headers(type)

    special_cases = {
        'CVPixelBufferRef': ['<WebCore/CVUtilities.h>'],
        'GCGLint': ['<WebCore/GraphicsTypesGL.h>'],
        'GenericPromise::Result': ['<wtf/NativePromise.h>'],
        'Inspector::EmulationOverrides': ['<WebCore/EmulationOverrides.h>'],
        'Inspector::ExtensionAppearance': ['"InspectorExtensionTypes.h"'],
        'Inspector::ExtensionError': ['"InspectorExtensionTypes.h"'],
        'Inspector::ExtensionTabID': ['"InspectorExtensionTypes.h"'],
        'Inspector::FrameResource': ['<WebCore/InspectorResourceUtilities.h>'],
        'Inspector::FrameResourceData': ['<WebCore/InspectorResourceUtilities.h>'],
        'Inspector::FrontendChannel::ConnectionType': ['<JavaScriptCore/InspectorFrontendChannel.h>'],
        'Inspector::InitiatorCallFrame': ['<WebCore/InspectorResourceUtilities.h>'],
        'Inspector::InitiatorData': ['<WebCore/InspectorResourceUtilities.h>'],
        'Inspector::InspectorTargetType': ['<JavaScriptCore/InspectorTarget.h>'],
        'Inspector::InspectorURLPattern': ['<WebCore/NetworkInterception.h>'],
        'Inspector::InterceptPattern': ['<WebCore/NetworkInterception.h>'],
        'Inspector::NetworkInterceptOwner': ['<WebCore/NetworkInterception.h>'],
        'Inspector::NetworkInterception': ['<WebCore/NetworkInterception.h>'],
        'Inspector::NetworkInterceptionAction': ['<WebCore/NetworkInterception.h>'],
        'Inspector::NetworkInterceptionErrorType': ['<WebCore/NetworkInterception.h>'],
        'Inspector::NetworkInterceptionPhase': ['<WebCore/NetworkInterception.h>'],
        'Inspector::NetworkInterceptionResolution': ['<WebCore/NetworkInterception.h>'],
        'Inspector::RequestExtras': ['<WebCore/InspectorResourceUtilities.h>'],
        'Inspector::ResourceType': ['<WebCore/InspectorResourceType.h>'],
        'Inspector::SearchMatch': ['<WebCore/InspectorResourceUtilities.h>'],
        'Inspector::SearchResult': ['<WebCore/InspectorResourceUtilities.h>'],
        'IPC::AsyncReplyID': ['"Connection.h"'],
        'IPC::MessageName': ['"MessageNames.h"'],
        'IPC::Signal': ['"IPCEvent.h"'],
        'IPC::Semaphore': ['"IPCSemaphore.h"'],
        'IPC::StreamServerConnectionHandle': ['"StreamServerConnection.h"'],
        'JSC::MessageLevel': ['<JavaScriptCore/ConsoleTypes.h>'],
        'JSC::MessageSource': ['<JavaScriptCore/ConsoleTypes.h>'],
        'JSC::MessageType': ['<JavaScriptCore/ConsoleTypes.h>'],
        'MachSendRight': ['<wtf/MachSendRight.h>'],
        'MachSendRightAnnotated': ['<wtf/MachSendRightAnnotated.h>'],
        'MediaTime': ['<wtf/MediaTime.h>'],
        'MonotonicTime': ['<wtf/MonotonicTime.h>'],
        'PAL::SessionID': ['<pal/SessionID.h>'],
        'PAL::UserInterfaceIdiom': ['<pal/system/ios/UserInterfaceIdiom.h>'],
        'PlatformXR::AnchorIdentifier': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::CompositionLayerType': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::DeviceLayer': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::FrameData': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::HitTestOptions': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::HitTestSource': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::LayerHandle': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::LayerInfo': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::LayerLayout': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::Pose': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::LayerUpdateMode': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::Layout': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::RateMapDescription': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::ReferenceSpaceType': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::RequestData': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::SessionFeature': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::SessionMode': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::TransientInputHitTestOptions': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::TransientInputHitTestSource': ['<WebCore/PlatformXR.h>'],
        'PlatformXR::VisibilityState': ['<WebCore/PlatformXR.h>'],
        'Seconds': ['<wtf/Seconds.h>'],
        'String': ['<wtf/text/WTFString.h>'],
        'StringImpl': ['<wtf/text/StringImpl.h>'],
        'std::monostate': [],
        'URL': ['<wtf/URLHash.h>'],
        'WTF::GenericPromise::Result': ['<wtf/NativePromise.h>'],
        'WTF::UUID': ['<wtf/UUID.h>'],
        'WallTime': ['<wtf/WallTime.h>'],
        'WebCore::AXDebugInfo': ['<WebCore/AXObjectTypes.h>'],
        'WebCore::AllowFragmentNavigationToCurrentURL': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::AccessibilityMode': ['<WebCore/AXObjectTypes.h>'],
        'WebCore::AccessibilityRemoteToken': ['<WebCore/AccessibilityRemoteToken.h>'],
        'WebCore::AccessibilitySearchCriteriaIPC': ['<WebCore/AXSearchManager.h>'],
        'WebCore::AriaNotifyData': ['<WebCore/AXAnnouncementTypes.h>'],
        'WebCore::LiveRegionAnnouncementData': ['<WebCore/AXAnnouncementTypes.h>'],
        'WebCore::AlternativeTextType': ['<WebCore/AlternativeTextClient.h>'],
        'WebCore::ApplyTrackingPrevention': ['<WebCore/TrackingPreventionTypes.h>'],
        'WebCore::AttachmentAssociatedElementType': ['<WebCore/AttachmentAssociatedElement.h>'],
        'WebCore::AttachmentIconRequest': ['<WebCore/AttachmentIcon.h>'],
        'WebCore::AttributedStringTextListID': ['<WebCore/AttributedString.h>'],
        'WebCore::AttributedStringTextTableID': ['<WebCore/AttributedString.h>'],
        'WebCore::AttributedStringTextTableBlockID': ['<WebCore/AttributedString.h>'],
        'WebCore::AudioInfo': ['<WebCore/TrackInfo.h>'],
        'WebCore::AudioSessionCategory': ['<WebCore/AudioSession.h>'],
        'WebCore::AudioSessionMode': ['<WebCore/AudioSession.h>'],
        'WebCore::AudioSessionRoutingArbitrationClient::DefaultRouteChanged': ['<WebCore/AudioSession.h>'],
        'WebCore::AudioSessionRoutingArbitrationError': ['<WebCore/AudioSession.h>'],
        'WebCore::AudioSessionMayResume': ['<WebCore/AudioSession.h>'],
        'WebCore::AudioSessionSoundStageSize': ['<WebCore/AudioSession.h>'],
        'WebCore::AutocorrectionResponse': ['<WebCore/AlternativeTextClient.h>'],
        'WebCore::AutoplayEventFlags': ['<WebCore/AutoplayEvent.h>'],
        'WebCore::BackForwardFrameItemIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::BackForwardFrameItemIdentifier': ['<WebCore/ProcessQualified.h>', '<WebCore/BackForwardFrameItemIdentifier.h>', '<wtf/ObjectIdentifier.h>'],
        'WebCore::BackForwardItemIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::BackForwardItemIdentifier': ['<WebCore/ProcessQualified.h>', '<WebCore/BackForwardItemIdentifier.h>', '<wtf/ObjectIdentifier.h>'],
        'WebCore::BlendMode': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::BlockPresentationIntent': ['<WebCore/FontAttributes.h>'],
        'WebCore::BrowsingContextGroupSwitchDecision': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::NavigationResponseProcessSwapReason': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::CaptionUserPreferencesDisplayMode': ['<WebCore/CaptionUserPreferences.h>'],
        'WebCore::CaptureSourceError': ['<WebCore/RealtimeMediaSource.h>'],
        'WebCore::CaretAnimatorType': ['<WebCore/CaretAnimator.h>'],
        'WebCore::CDMInstanceSessionLoadFailure': ['<WebCore/CDMInstanceSession.h>'],
        'WebCore::CDMInstanceSuccessValue': ['<WebCore/CDMInstanceSession.h>'],
        'WebCore::CDMInstanceAllowDistinctiveIdentifiers': ['<WebCore/CDMInstanceSession.h>'],
        'WebCore::CDMInstanceAllowPersistentState': ['<WebCore/CDMInstanceSession.h>'],
        'WebCore::CDMInstanceHDCPStatus': ['<WebCore/CDMInstanceSession.h>'],
        'WebCore::CDMPrivateLocalStorageAccess': ['<WebCore/CDMPrivate.h>'],
        'WebCore::COEPDisposition': ['<WebCore/CrossOriginEmbedderPolicy.h>'],
        'WebCore::ClearProvisionalItem': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::ColorSchemePreference': ['<WebCore/DocumentLoader.h>'],
        'WebCore::CompositeMode': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::CompositeOperator': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::CryptoKey::Data': ['<WebCore/CryptoKey.h>'],
        'WebCore::COOPDisposition': ['<WebCore/CrossOriginOpenerPolicy.h>'],
        'WebCore::CreateNewGroupForHighlight': ['<WebCore/AppHighlight.h>'],
        'WebCore::CrossOriginOpenerPolicyValue': ['<WebCore/CrossOriginOpenerPolicy.h>'],
        'WebCore::CrossSiteNavigationDataTransferFlag': ['<WebCore/CrossSiteNavigationDataTransfer.h>'],
        'WebModel::Float3': ['"Float3.h"'],
        'WebModel::Float4x4': ['"Float4x4.h"'],
        'WebModel::SkinningData': ['"ModelTypes.h"'],
        'WebModel::BlendShapeData': ['"ModelTypes.h"'],
        'WebModel::RenormalizationData': ['"ModelTypes.h"'],
        'WebModel::DeformationData': ['"ModelTypes.h"'],
        'WebModel::MeshDescriptor': ['"ModelTypes.h"'],
        'WebModel::UpdateMeshDescriptor': ['"ModelTypes.h"'],
        'WebModel::ImageAsset': ['"ModelTypes.h"'],
        'WebModel::ImageAssetSwizzle': ['"ModelTypes.h"'],
        'WebModel::UpdateTextureDescriptor': ['"ModelTypes.h"'],
        'WebModel::UpdateMaterialDescriptor': ['"ModelTypes.h"'],
        'WebModel::TypedResourceId': ['"ModelTypes.h"'],
        'WebModel::PortalContentSource': ['"ModelTypes.h"'],
        'WebModel::MeshPart': ['"ModelTypes.h"'],
        'WebModel::VertexAttributeFormat': ['"ModelTypes.h"'],
        'WebModel::VertexLayout': ['"ModelTypes.h"'],
        'WebCore::DiagnosticLoggingDictionary': ['<WebCore/DiagnosticLoggingClient.h>'],
        'WebCore::DiagnosticLoggingDomain': ['<WebCore/DiagnosticLoggingDomain.h>'],
        'WebCore::DictationContext': ['<WebCore/DictationContext.h>'],
        'WebCore::DMABufBufferAttributes': ['<WebCore/DMABufBufferAttributes.h>'],
        'WebCore::DocumentMarkerLineStyle': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::DocumentSyncSerializationData': ['<WebCore/DocumentSyncData.h>'],
        'WebCore::DOMCacheIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::DOMCacheEngine::CacheIdentifierOrError': ['<WebCore/DOMCacheEngine.h>'],
        'WebCore::DOMCacheEngine::RemoveCacheIdentifierOrError': ['<WebCore/DOMCacheEngine.h>'],
        'WebCore::DOMPasteAccessCategory': ['<WebCore/DOMPasteAccess.h>'],
        'WebCore::DOMPasteAccessResponse': ['<WebCore/DOMPasteAccess.h>'],
        'WebCore::DragApplicationFlags': ['<WebCore/DragData.h>'],
        'WebCore::DragEventTargetData': ['<WebCore/DragEventTargetData.h>'],
        'WebCore::DragHandlingMethod': ['<WebCore/DragActions.h>'],
        'WebCore::DragOperation': ['<WebCore/DragActions.h>'],
        'WebCore::DragSourceAction': ['<WebCore/DragActions.h>'],
        'WebCore::DynamicRangeMode': ['<WebCore/PlatformScreen.h>'],
        'WebCore::ElementAnimationContext': ['<WebCore/ElementAnimationContext.h>'],
        'WebCore::ElementContext': ['<WebCore/ElementContext.h>'],
        'WebCore::EncryptionBoxType': ['<WebCore/TrackInfo.h>'],
        'WebCore::EventMakesGamepadsVisible': ['<WebCore/GamepadProviderClient.h>'],
        'WebCore::ExceptionDetails': ['<WebCore/JSDOMExceptionHandling.h>'],
        'WebCore::FontInternalAttributes': ['<WebCore/Font.h>'],
        'WebCore::FileChooserSettings': ['<WebCore/FileChooser.h>'],
        'WebCore::FillLightMode': ['<WebCore/FillLightMode.h>'],
        'WebCore::FindSelectionInFrame': ['<WebCore/Page.h>'],
        'WebCore::FileSystemHandleGlobalIdentifier': ['<WebCore/FileSystemHandleGlobalIdentifier.h>'],
        'WebCore::FirstPartyWebsiteDataRemovalMode': ['<WebCore/TrackingPreventionTypes.h>'],
        'WebCore::FontChanges': ['<WebCore/FontAttributeChanges.h>'],
        'WebCore::FontPlatformDataAttributes': ['<WebCore/FontPlatformData.h>'],
        'WebCore::FontCustomPlatformSerializedData': ['<WebCore/FontCustomPlatformData.h>'],
        'WebCore::FontSmoothingMode': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::FoundElementInRemoteFrame': ['<WebCore/FocusControllerTypes.h>'],
        'WebCore::FragmentedSharedBuffer': ['<WebCore/SharedBuffer.h>'],
        'WebCore::AXFrameGeometry': ['<WebCore/AXObjectTypes.h>'],
        'WebCore::FrameGeometryUpdate': ['<WebCore/FrameGeometrySyncData.h>'],
        'WebCore::AXRemoteFrameSelectedTextChange': ['<WebCore/AXObjectTypes.h>'],
        'WebCore::FrameIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::FrameLoadType': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::FrameTreeSyncSerializationData': ['<WebCore/FrameTreeSyncData.h>'],
        'WebCore::FloatBoxExtent': ['"PageClient.h"'],
        'WebCore::FromDownloadAttribute': ['<WebCore/LocalFrameLoaderClient.h>'],
        'WebCore::GCGLExtension': ['<WebCore/GCGLExtension.h>'],
        'WebCore::GenericCueData': ['<WebCore/InbandGenericCue.h>'],
        'WebCore::GlyphBufferAdvance': ['<WebCore/GlyphBufferMembers.h>'],
        'WebCore::GlyphBufferGlyph': ['<WebCore/GlyphBufferMembers.h>'],
        'WebCore::GrammarDetail': ['<WebCore/TextCheckerClient.h>'],
        'WebCore::GlyphBufferAdvance': ['<WebCore/GlyphBufferMembers.h>'],
        'WebCore::GlyphBufferGlyph': ['<WebCore/GlyphBufferMembers.h>'],
        'WebCore::GraphicsContextGL::ExternalImageSource': ['<WebCore/GraphicsContextGL.h>'],
        'WebCore::GraphicsContextGL::ExternalSyncSource': ['<WebCore/GraphicsContextGL.h>'],
        'WebCore::GCGLAttribActiveInfo': ['<WebCore/GraphicsContextGLActiveInfo.h>'],
        'WebCore::GCGLUniformActiveInfo': ['<WebCore/GraphicsContextGLActiveInfo.h>'],
        'WebCore::GCGLTransformFeedbackActiveInfo': ['<WebCore/GraphicsContextGLActiveInfo.h>'],
        'WebCore::GraphicsContextGLFlipY': ['<WebCore/GraphicsContextGL.h>'],
        'WebCore::GraphicsContextGLSimulatedEventForTesting': ['<WebCore/GraphicsContextGL.h>'],
        'WebCore::GraphicsContextGLSurfaceBuffer': ['<WebCore/GraphicsContextGL.h>'],
        'WebCore::GraphicsContextGLVideoUploadRecord': ['<WebCore/GraphicsContextGL.h>'],
        'WebCore::GraphicsDropShadow': ['<WebCore/GraphicsStyle.h>'],
        'WebCore::GraphicsLayerKeyframeValueList': ['<WebCore/GraphicsLayerKeyframeValueList.h>'],
        'WebCore::HasActiveGeolocationRequests': ['<WebCore/GeolocationClient.h>'],
        'WebCore::HasAvailableTargets': ['<WebCore/MediaSessionHelperIOS.h>'],
        'WebCore::HasInsecureContent': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::HasUserGestureOrNoUserGestureRequired': ['<WebCore/DocumentStorageAccess.h>'],
        'WebCore::Headroom': ['<WebCore/ImageTypes.h>'],
        'WebCore::HighlightRequestOriginatedInApp': ['<WebCore/AppHighlight.h>'],
        'WebCore::HighlightVisibility': ['<WebCore/HighlightVisibility.h>'],
        'WebCore::IFrameUnloadReason': ['<WebCore/LocalFrameLoaderClient.h>'],
        'WebCore::InterpolationQuality': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::ImageBufferTransferHandle': ['<WebCore/ImageBuffer.h>'],
        'WebCore::ImageBufferParameters': ['<WebCore/ImageBuffer.h>'],
        'WebCore::ImageDecoderFrameInfo': ['<WebCore/ImageDecoder.h>'],
        'WebCore::ImageDecodingError': ['<WebCore/ImageUtilities.h>'],
        'WebCore::InbandTextTrackPrivateMode': ['<WebCore/InbandTextTrackPrivate.h>'],
        'WebCore::IncludeSecureCookies': ['<WebCore/CookieJar.h>'],
        'WebCore::IndexIDToIndexKeyMap': ['<WebCore/IndexKey.h>'],
        'WebCore::IndexedDB::ObjectStoreOverwriteMode': ['<WebCore/IndexedDB.h>'],
        'WebCore::InheritedFrameState': ['<WebCore/AXObjectTypes.h>'],
        'WebCore::InputMode': ['<WebCore/InputMode.h>'],
        'WebCore::InspectorBackendClientDeveloperPreference': ['<WebCore/InspectorBackendClient.h>'],
        'WebCore::InspectorFrontendClientAppearance': ['<WebCore/InspectorFrontendClient.h>'],
        'WebCore::InspectorFrontendClient::SaveMode': ['<WebCore/InspectorFrontendClient.h>'],
        'WebCore::InspectorFrontendClientSaveData': ['<WebCore/InspectorFrontendClient.h>'],
        'WebCore::InspectorOverlayHighlight': ['<WebCore/InspectorOverlay.h>'],
        'WebCore::InteractiveModelElementHitTestResult': ['<WebCore/InteractiveModelElementHitTestResult.h>'],
        'WebCore::IsLoggedIn': ['<WebCore/IsLoggedIn.h>'],
        'WebCore::IDBResourceObjectIdentifier': ['<WebCore/IDBResourceIdentifier.h>'],
        'WebCore::ISOWebVTTCue': ['<WebCore/ISOVTTCue.h>'],
        'WebCore::KeypressCommand': ['<WebCore/KeyboardEvent.h>'],
        'WebCore::LastKnownMousePositionSource': ['<WebCore/EventHandler.h>'],
        'WebCore::LastNavigationWasAppInitiated': ['<WebCore/ServiceWorkerClientData.h>'],
        'WebCore::LegacyCDMSessionClient::MediaKeyErrorCode': ['<WebCore/LegacyCDMSession.h>'],
        'WebCore::LineCap': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::LineJoin': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::PackedColor::RGBA': ['<WebCore/ColorTypes.h>'],
        'WebCore::PaginationMode': ['<WebCore/Pagination.h>'],
        'WebCore::ImageBufferTransferIdentifier': ['<WebCore/ImageBufferTransferIdentifier.h>'],
        'WebCore::PlatformLayerIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::PlatformMediaSessionRemoteControlCommandType': ['<WebCore/PlatformMediaSession.h>'],
        'WebCore::PlatformMediaSessionRemoteCommandArgument': ['<WebCore/PlatformMediaSession.h>'],
        'WebCore::PlayingToAutomotiveHeadUnit': ['<WebCore/MediaSessionHelperIOS.h>'],
        'WebCore::PlaybackSessionModelExternalPlaybackTargetType': ['<WebCore/PlaybackSessionModel.h>'],
        'WebCore::QualifiedMediaSessionIdentifier': ['<WebCore/ProcessQualified.h>', '<WebCore/MediaSessionIdentifier.h>', '<wtf/ObjectIdentifier.h>'],
        'WebCore::QualifiedPageIdentifier': ['<WebCore/ProcessQualified.h>', '<WebCore/PageIdentifier.h>', '<wtf/ObjectIdentifier.h>'],
        'WebCore::IsNavigationToCurrentFragment': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::LockBackForwardList': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::MediaPlaybackTargetMockState': ['<WebCore/MediaPlaybackTargetMock.h>'],
        'WebCore::MediaPlayerBufferingPolicy': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaPlayerMediaEngineIdentifier': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaPlayerPitchCorrectionAlgorithm': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaPlayerPreload': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaPlayerSupportsType': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaPlayerVideoGravity': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaPlayerViewportVisibility': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaEngineSupportParameters': ['<WebCore/MediaPlayer.h>'],
        'WebCore::MediaPlayerLoadOptions': ['<WebCore/MediaPlayer.h>'],
        'WebCore::MediaPlayerReadyState': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaPlayerSoundStageSize': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::MediaProducerMediaCaptureKind': ['<WebCore/MediaProducer.h>'],
        'WebCore::MediaProducerMediaState': ['<WebCore/MediaProducer.h>'],
        'WebCore::MediaProducerMutedState': ['<WebCore/MediaProducer.h>'],
        'WebCore::MediaPromise::Result': ['<WebCore/MediaPromiseTypes.h>'],
        'WebCore::MediaSamplesBlock::MediaSampleItem': ['<WebCore/MediaSample.h>'],
        'WebCore::MediaSessionRestriction': ['<WebCore/PlatformMediaSessionTypes.h>'],
        'WebCore::MediaSessionRestrictions': ['<WebCore/PlatformMediaSessionTypes.h>'],
        'WebCore::MediaSettingsRange': ['<WebCore/MediaSettingsRange.h>'],
        'WebCore::MediaSourcePrivateAddStatus': ['<WebCore/MediaSourcePrivate.h>'],
        'WebCore::MediaSourcePrivateEndOfStreamStatus': ['<WebCore/MediaSourcePrivate.h>'],
        'WebCore::MediaSourceReadyState': ['<WebCore/MediaSourcePrivate.h>'],
        'WebCore::MediaTimePromise::Result': ['<WebCore/MediaPromiseTypes.h>'],
        'WebCore::MessagePortChannelProvider::HasActivity': ['<WebCore/MessagePortChannelProvider.h>'],
        'WebCore::ModalContainerControlType': ['<WebCore/ModalContainerTypes.h>'],
        'WebCore::ModalContainerDecision': ['<WebCore/ModalContainerTypes.h>'],
        'WebCore::ModelSceneGraphAsTextOptions': ['<WebCore/ModelPlayer.h>'],
        'WebCore::MouseEventPolicy': ['<WebCore/DocumentLoader.h>'],
        'WebCore::NavigationIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::NavigationIdentifier': ['<WebCore/ProcessQualified.h>', '<WebCore/NavigationIdentifier.h>', '<wtf/ObjectIdentifier.h>'],
        'WebCore::NetworkTransactionInformation': ['<WebCore/NetworkLoadInformation.h>'],
        'WebCore::NavigationUpgradeToHTTPSBehavior': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::NowPlayingMetadata': ['<WebCore/NowPlayingInfo.h>'],
        'WebCore::NowPlayingCandidateState': ['<WebCore/NowPlayingInfo.h>'],
        'WebCore::NowPlayingSelectionState': ['<WebCore/NowPlayingInfo.h>'],
        'WebCore::OpaqueOriginIdentifier': ['<WebCore/SecurityOriginData.h>'],
        'WebCore::PasteboardCustomData': ['<WebCore/Pasteboard.h>'],
        'WebCore::PasteboardBuffer': ['<WebCore/Pasteboard.h>'],
        'WebCore::PasteboardImage': ['<WebCore/Pasteboard.h>'],
        'WebCore::PasteboardURL': ['<WebCore/Pasteboard.h>'],
        'WebCore::PasteboardWebContent': ['<WebCore/Pasteboard.h>'],
        'WebCore::PathArc': ['<WebCore/PathSegmentData.h>'],
        'WebCore::PathArcColorThickness': ['<WebCore/PathSegmentData.h>'],
        'WebCore::PathClosedArc': ['<WebCore/PathSegmentData.h>'],
        'WebCore::PathDataBezierCurve': ['<WebCore/PathSegmentData.h>'],
        'WebCore::PathDataLine': ['<WebCore/PathSegmentData.h>'],
        'WebCore::PathDataLineColorThickness': ['<WebCore/PathSegmentData.h>'],
        'WebCore::PathDataQuadCurve': ['<WebCore/PathSegmentData.h>'],
        'WebCore::PatternParameters': ['<WebCore/Pattern.h>'],
        'WebCore::PixelFormat': ['<WebCore/ImageBufferBackend.h>'],
        'WebCore::PhotoCapabilitiesOrError': ['<WebCore/RealtimeMediaSource.h>'],
        'WebCore::PlatformTextTrackData': ['<WebCore/PlatformTextTrack.h>'],
        'WebCore::PlatformEventModifier': ['<WebCore/PlatformEvent.h>'],
        'WebCore::PlatformMediaSessionMediaType': ['<WebCore/PlatformMediaSessionTypes.h>'],
        'WebCore::PlatformWheelEventPhase': ['<WebCore/PlatformWheelEvent.h>'],
        'WebCore::PlaybackSessionModelPlaybackState': ['<WebCore/PlaybackSessionModel.h>'],
        'WebCore::PlaybackTargetClientContextID': ['<WebCore/PlaybackTargetClientContextIdentifier.h>'],
        'WebCore::PluginInfo': ['<WebCore/PluginData.h>'],
        'WebCore::PolicyAction': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::PortalActionKind': ['<WebCore/PortalAction.h>'],
        'WebCore::PortalHostedLayer': ['<WebCore/PortalTransform.h>'],
        'WebCore::PortalHostedLayerKind': ['<WebCore/PortalTransform.h>'],
        'WebCore::PortalHostedLayerSelection': ['<WebCore/PortalTransform.h>'],
        'WebCore::NonSerializedDataIdentifier': ['<WebCore/NonSerializedDataIdentifier.h>'],
        'WebCore::PreserveResolution': ['<WebCore/ImageBufferBackend.h>'],
        'WebCore::ProcessIdentifier': ['<WebCore/ProcessIdentifier.h>'],
        'WebCore::PushSubscriptionIdentifier': ['<WebCore/PushSubscriptionIdentifier.h>'],
        'WebCore::PixelBufferSourceView': ['<WebCore/PixelBuffer.h>'],
        'WebCore::ReasonForDismissingAlternativeText': ['<WebCore/AlternativeTextClient.h>'],
        'WebCore::RecentSearch': ['<WebCore/SearchPopupMenu.h>'],
        'WebCore::RedEyeReduction': ['<WebCore/RedEyeReduction.h>'],
        'WebCore::ResourceResponseSource': ['<WebCore/ResourceResponseBase.h>'],
        'WebCore::RestoredFromBackForwardCache': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::ReloadOption': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::RenderAsTextFlag': ['<WebCore/RenderTreeAsText.h>'],
        'WebCore::RenderingPurpose': ['<WebCore/RenderingMode.h>'],
        'WebCore::RequestStorageAccessResult': ['<WebCore/DocumentStorageAccess.h>'],
        'WebCore::RequiresClipToRect': ['<WebCore/GraphicsContext.h>'],
        'WebCore::RequiresScriptTrackingPrivacy': ['<WebCore/TrackingPreventionTypes.h>'],
        'WebCore::RouteSharingPolicy': ['<WebCore/AudioSession.h>'],
        'WebCore::RubberBandingBehavior': ['<WebCore/ScrollTypes.h>'],
        'WebCore::SameSiteStrictEnforcementEnabled': ['<WebCore/TrackingPreventionTypes.h>'],
        'WebCore::SamplesRendererTrackIdentifier':  ['<WebCore/AudioVideoRenderer.h>'],
        'WebCore::ScriptExecutionContextIdentifier': ['<WebCore/ProcessQualified.h>', '<WebCore/ScriptExecutionContextIdentifier.h>', '<wtf/ObjectIdentifier.h>'],
        'WebCore::ScriptTrackingPrivacyFlag': ['<WebCore/ScriptTrackingPrivacyCategory.h>'],
        'WebCore::ScopedResourceLoaderIdentifier': ['<WebCore/ProcessQualified.h>', '<WebCore/ResourceLoaderIdentifier.h>'],
        'WebCore::ScheduleLocationChangeResult': ['<WebCore/NavigationScheduler.h>'],
        'WebCore::ScrollUpdate': ['<WebCore/ScrollingCoordinatorTypes.h>'],
        'WebCore::ScrollRequestIdentifier': ['<WebCore/ScrollingCoordinatorTypes.h>'],
        'WebCore::ScrollRectToVisibleOptions': ['<WebCore/RenderLayer.h>'],
        'WebCore::ScrollbarMode': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollbarOverlayStyle': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollbarStyle': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollDirection': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollIsAnimated': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollGranularity': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollPinningBehavior': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollbarOrientation': ['<WebCore/ScrollTypes.h>'],
        'WebCore::ScrollingNodeIdentifier': ['"GeneratedSerializers.h"'],
        'WebCore::SecurityPolicyViolationEventInit': ['<WebCore/SecurityPolicyViolationEvent.h>'],
        'WebCore::SeekTarget': ['<WebCore/MediaPlayer.h>'],
        'WebCore::SelectionDirection': ['<WebCore/VisibleSelection.h>'],
        'WebCore::SelectionGeometry': ['"EditorState.h"'],
        'WebCore::ServiceWorkerIsInspectable': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::ServiceWorkerJobIdentifier': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::ServiceWorkerOrClientData': ['<WebCore/ServiceWorkerTypes.h>', '<WebCore/ServiceWorkerClientData.h>', '<WebCore/ServiceWorkerData.h>'],
        'WebCore::ServiceWorkerOrClientIdentifier': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::ServiceWorkerRegistrationIdentifier': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::ServiceWorkerRegistrationState': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::ServiceWorkerState': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::ShapeDetection::BarcodeDetectorOptions': ['<WebCore/BarcodeDetectorOptionsInterface.h>'],
        'WebCore::ShapeDetection::BarcodeFormat': ['<WebCore/BarcodeFormatInterface.h>'],
        'WebCore::ShapeDetection::DetectedBarcode': ['<WebCore/DetectedBarcodeInterface.h>'],
        'WebCore::ShapeDetection::DetectedFace': ['<WebCore/DetectedFaceInterface.h>'],
        'WebCore::ShapeDetection::DetectedText': ['<WebCore/DetectedTextInterface.h>'],
        'WebCore::ShapeDetection::FaceDetectorOptions': ['<WebCore/FaceDetectorOptionsInterface.h>'],
        'WebCore::ShareableResourceHandle': ['<WebCore/ShareableResource.h>'],
        'WebCore::SharedWorkerObjectIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::ShareDataWithParsedURL': ['<WebCore/ShareData.h>'],
        'WebCore::ShouldContinuePolicyCheck': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::ShouldDiscardAlpha': ['<WebCore/GraphicsContext.h>'],
        'WebCore::ShouldFocusElement': ['<WebCore/FocusControllerTypes.h>'],
        'WebCore::ShouldGoToHistoryItem': ['<WebCore/LocalFrameLoaderClient.h>'],
        'WebCore::ShouldNotifyWhenResolved': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::ShouldPause': ['<WebCore/MediaSessionHelperIOS.h>'],
        'WebCore::ShouldSample': ['<WebCore/DiagnosticLoggingClient.h>'],
        'WebCore::SourceBufferAppendMode': ['<WebCore/SourceBufferPrivate.h>'],
        'WebCore::SourceBufferEvictionData': ['<WebCore/SourceBufferPrivateClient.h>'],
        'WebCore::StageModeOperation': ['<WebCore/StageModeOperations.h>'],
        'WebCore::StorageAccessPromptWasShown': ['<WebCore/DocumentStorageAccess.h>'],
        'WebCore::StorageAccessScope': ['<WebCore/DocumentStorageAccess.h>'],
        'WebCore::StorageAccessWasGranted': ['<WebCore/DocumentStorageAccess.h>'],
        'WebCore::StrokeStyle': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::SupportedPluginIdentifier': ['<WebCore/PluginData.h>'],
        'WebCore::SupportsAirPlayVideo': ['<WebCore/MediaSessionHelperIOS.h>'],
        'WebCore::SuspendedUnderLock': ['<WebCore/MediaSessionHelperIOS.h>'],
        'WebCore::SWServerConnectionIdentifier': ['<WebCore/ServiceWorkerTypes.h>'],
        'WebCore::TargetedElementAdjustment': ['<WebCore/ElementTargetingTypes.h>'],
        'WebCore::TargetedElementInfo': ['<WebCore/ElementTargetingTypes.h>'],
        'WebCore::TargetedElementRequest': ['<WebCore/ElementTargetingTypes.h>'],
        'WebCore::TargetedFrameContent': ['<WebCore/ElementTargetingTypes.h>'],
        'WebCore::TargetedTextSearchResult': ['<WebCore/ElementTargetingTypes.h>'],
        'WebCore::RemoteMessageCallFrame': ['<WebCore/RemoteFrameClient.h>'],
        'WebCore::TextAnimationData': ['<WebCore/TextAnimationTypes.h>'],
        'WebCore::TextAnimationRunMode': ['<WebCore/TextAnimationTypes.h>'],
        'WebCore::TextAnimationType': ['<WebCore/TextAnimationTypes.h>'],
        'WebCore::TextCheckingRequestData': ['<WebCore/TextChecking.h>'],
        'WebCore::TextCheckingResult': ['<WebCore/TextCheckerClient.h>'],
        'WebCore::TextCheckingType': ['<WebCore/TextChecking.h>'],
        'WebCore::TextDrawingModeFlags': ['<WebCore/GraphicsTypes.h>'],
        'WebCore::TextEffectData': ['<WebCore/TextAnimationTypes.h>'],
        'WebCore::TextExtraction::Item': ['<WebCore/TextExtractionTypes.h>'],
        'WebCore::TextExtraction::Result': ['<WebCore/TextExtractionTypes.h>'],
        'WebCore::TextIndicatorData': ['<WebCore/TextIndicator.h>'],
        'WebCore::TextIndicatorLifetime': ['<WebCore/TextIndicator.h>'],
        'WebCore::TextManipulationControllerManipulationResult': ['<WebCore/TextManipulationControllerManipulationFailure.h>'],
        'WebCore::TextManipulationTokenIdentifier': ['<WebCore/TextManipulationToken.h>'],
        'WebCore::ThirdPartyCookieBlockingMode': ['<WebCore/ThirdPartyCookieBlockingMode.h>'],
        'WebCore::TrackID': ['<WebCore/TrackBase.h>'],
        'WebCore::TrackInfo::TrackType': ['<WebCore/TrackInfo.h>'],
        'WebCore::TrackInfoTrackType': ['<WebCore/TrackInfo.h>'],
        'WebCore::UserGestureTokenIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::UserGestureTokenData': ['<WebCore/UserGestureIndicator.h>'],
        'WebCore::VideoInfo': ['<WebCore/TrackInfo.h>'],
        'WebCore::VideoRendererPreference': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::VideoRendererPreferences': ['<WebCore/MediaPlayerEnums.h>'],
        'WebCore::WindowIdentifier': ['<WebCore/GlobalWindowIdentifier.h>'],
        'WebCore::WritingTools::Context': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::ContextID': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::Action': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::TextSuggestion': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::Behavior': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::Session': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::Session::Type': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::Session::CompositionType': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::Session::ID': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::TextSuggestion::ID': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::WritingTools::TextSuggestionState': ['<WebCore/WritingToolsTypes.h>'],
        'WebCore::UsedLegacyTLS': ['<WebCore/ResourceResponseBase.h>'],
        'WebCore::UsedPortalTransform': ['<WebCore/PortalTransform.h>'],
        'WebCore::VideoFrameRotation': ['<WebCore/VideoFrame.h>'],
        'WebCore::GPUVideoEncoderFrameInfo': ['<WebCore/GPUVideoEncoder.h>'],
        'WebCore::VideoPlaybackQualityMetrics': ['<WebCore/VideoPlaybackQualityMetrics.h>'],
        'WebCore::VideoPresetData': ['<WebCore/VideoPreset.h>'],
        'WebCore::JSHandleIdentifier': ['<WebCore/WebKitJSHandle.h>'],
        'WebCore::WebLockIdentifierID': ['"GeneratedSerializers.h"'],
        'WebCore::WheelEventProcessingSteps': ['<WebCore/ScrollingCoordinatorTypes.h>'],
        'WebCore::WheelEventTestMonitorDeferReason': ['<WebCore/WheelEventTestMonitor.h>'],
        'WebCore::WheelScrollGestureState': ['<WebCore/PlatformWheelEvent.h>'],
        'WebCore::WillContinueLoading': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::WillInternallyHandleFailure': ['<WebCore/FrameLoaderTypes.h>'],
        'WebCore::WebTransportStreamIdentifier': ['"WebTransportSession.h"'],
        'WebCore::WebTransportSendGroupIdentifier': ['<WebCore/WebTransportSendGroup.h>'],
        'WebKit::ActivityStateChangeID': ['"DrawingAreaInfo.h"'],
        'WebKit::AllowOverwrite': ['"DownloadID.h"'],
        'WebKit::AppPrivacyReportTestingData': ['"AppPrivacyReport.h"'],
        'WebKit::AuthenticationChallengeIdentifier': ['"IdentifierTypes.h"'],
        'WebKit::BackForwardItemIdentifiers': ['"SessionState.h"'],
        'WebKit::BufferInSetType': ['"BufferIdentifierSet.h"'],
        'WebKit::BufferSetBackendHandle': ['"BufferAndBackendInfo.h"'],
        'WebKit::CallDownloadDidStart': ['"DownloadManager.h"'],
        'WebKit::CompletesDoubleClick': ['"GestureTypes.h"'],
        'WebKit::ConsumerSharedCARingBufferHandle': ['"SharedCARingBuffer.h"'],
        'WebKit::ContentWorldIdentifier': ['"ContentWorldShared.h"'],
        'WebKit::ContentWorldData': ['"ContentWorldData.h"'],
        'WebKit::ContentWorldOption': ['"ContentWorldShared.h"'],
        'WebKit::ContextMenuForDragRequestIdentifier': ['"IdentifierTypes.h"'],
        'WebKit::DidCacheOutgoingDocument': ['"SessionState.h"'],
        'WebKit::DocumentEditingContextRequest': ['"DocumentEditingContext.h"'],
        'WebKit::DragEventForwardingData': ['"DragEventForwardingData.h"'],
        'WebKit::DragOperationResult': ['"DragEventForwardingData.h"'],
        'WebKit::DrawingAreaIdentifier': ['"DrawingAreaInfo.h"'],
        'WebKit::FindDecorationStyle': ['"WebFindOptions.h"'],
        'WebKit::FindOptions': ['"WebFindOptions.h"'],
        'WebKit::FrameState': ['"SessionState.h"'],
        'WebKit::FrameTraversalResult': ['"GoToBackForwardItemParameters.h"'],
        'WebKit::GestureRecognizerState': ['"GestureTypes.h"'],
        'WebKit::GestureType': ['"GestureTypes.h"'],
        'WebKit::IPCTesterChoice': ['"IPCTesterPayload.h"'],
        'WebKit::IPCTesterColor': ['"IPCTesterPayload.h"'],
        'WebKit::IPCTesterFlag': ['"IPCTesterPayload.h"'],
        'WebKit::IPCTesterInner': ['"IPCTesterPayload.h"'],
        'WebKit::IPCTesterNode': ['"IPCTesterPayload.h"'],
        'WebKit::IPCTesterPayload': ['"IPCTesterPayload.h"'],
        'WebKit::IPCTesterVariant': ['"IPCTesterPayload.h"'],
        'WebKit::InputType': ['"FocusedElementInformation.h"'],
        'WebKit::JSObjectID': ['"JavaScriptEvaluationResult.h"'],
        'WebKit::SelectionInSnapshot': ['"ImageOptions.h"'],
        'WebKit::SnapshotOption': ['"ImageOptions.h"'],
        'WebKit::LastNavigationWasAppInitiated': ['"AppPrivacyReport.h"'],
        'WebKit::LayerHostingContextID': ['"LayerHostingContext.h"'],
        'WebKit::MessageBatchIdentifier': ['"NetworkConnectionToWebProcess.h"'],
        'WebKit::NavigationResponseForProcessSwap': ['"NavigationResponseProcessSwap.h"'],
        'WebKit::NavigationResponseWithoutProcessSwap': ['"NavigationResponseProcessSwap.h"'],
        'WebKit::NetworkActivityTracker::CompletionCode': ['"NetworkActivityTracker.h"'],
        'WebKit::PageGroupIdentifier': ['"IdentifierTypes.h"'],
        'WebKit::PDFAccessibilityDisplayModeState': ['"PDFAccessibilityDisplayModeState.h"'],
        'WebKit::PDFPluginDisplayMode': ['"PDFDisplayMode.h"'],
        'WebKit::PolicyListenerIdentifier': ['"PolicyListenerIdentifier.h"'],
        'WebKit::RealmIdentifier': ['"IdentifierTypes.h"'],
        'WebKit::PaymentSetupConfiguration': ['"PaymentSetupConfigurationWebKit.h"'],
        'WebKit::PaymentSetupFeatures': ['"ApplePayPaymentSetupFeaturesWebKit.h"'],
        'WebKit::PrepareSelectionForContextMenuResult': ['"RevealItem.h"'],
        'WebKit::ImageBufferSetPrepareBufferForDisplayInputData': ['"PrepareBackingStoreBuffersData.h"'],
        'WebKit::ImageBufferSetPrepareBufferForDisplayOutputData': ['"PrepareBackingStoreBuffersData.h"'],
        'WebKit::WebRTCNetwork::EcnMarking': ['"RTCNetwork.h"'],
        'WebKit::WebRTCNetwork::IPAddress': ['"RTCNetwork.h"'],
        'WebKit::WebRTCNetwork::SocketAddress': ['"RTCNetwork.h"'],
        'WebKit::ReloadFromOrigin': ['"WebExtensionTab.h"'],
        'WebKit::RemoteLayerBackingStoreProperties': ['"RemoteLayerBackingStoreProperties.h"'],
        'WebKit::RemoteVideoFrameReadReference': ['"RemoteVideoFrameIdentifier.h"'],
        'WebKit::RemoteVideoFrameReference': ['"RemoteVideoFrameIdentifier.h"'],
        'WebKit::RemoteVideoFrameWriteReference': ['"RemoteVideoFrameIdentifier.h"'],
        'WebKit::RemoteNativeImageReference': ['"RemoteNativeImageIdentifier.h"'],
        'WebKit::RemoteNativeImageReadReference': ['"RemoteNativeImageIdentifier.h"'],
        'WebKit::RemoteGPUIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::RemoteNativeImageWriteReference': ['"RemoteNativeImageIdentifier.h"'],
        'WebKit::RespectSelectionAnchor': ['"GestureTypes.h"'],
        'WebKit::SandboxExtensionHandle': ['"SandboxExtension.h"'],
        'WebKit::ScriptTrackingPrivacyHost': ['"ScriptTrackingPrivacyFilter.h"'],
        'WebKit::ScriptTrackingPrivacyRules': ['"ScriptTrackingPrivacyFilter.h"'],
        'WebKit::SelectionExtentAnchor': ['"GestureTypes.h"'],
        'WebKit::SelectionFlags': ['"GestureTypes.h"'],
        'WebKit::SelectionTouch': ['"GestureTypes.h"'],
        'WebKit::SelectWithGestureResult': ['"GestureTypes.h"'],
        'WebKit::SwapBuffersDisplayRequirement': ['"PrepareBackingStoreBuffersData.h"'],
        'WebKit::SwiftIPCTestPoint': ['"SwiftIPCTestTypes.h"'],
        'WebKit::TapIdentifier': ['"IdentifierTypes.h"'],
        'WebKit::TextCheckerRequestID': ['"IdentifierTypes.h"'],
        'WebKit::TextInteractionSource': ['"GestureTypes.h"'],
        'WebKit::WebEventType': ['"WebEvent.h"'],
        'WebKit::WebEventInputSource': ['"WebEvent.h"'],
        'WebKit::WebExtensionContextInstallReason': ['"WebExtensionContextParameters.h"'],
        'WebKit::WebExtensionContextWindowIsClosing': ['"WebExtensionContextParameters.h"'],
        'WebKit::WebExtensionCookieFilterParameters': ['"WebExtensionCookieParameters.h"'],
        'WebKit::WebExtensionError': ['"WebExtensionError.h"'],
        'WebKit::WebExtensionSidebarSide': ['"WebExtensionSidebarParameters.h"'],
        'WebKit::WebExtensionTabImageFormat': ['"WebExtensionTab.h"'],
        'WebKit::WebExtensionWindowTypeFilter': ['"WebExtensionWindow.h"'],
        'WebKit::WebModelIdentifier': ['"WebModelIdentifier.h"'],
        'WebKit::WebGPU::BindGroupDescriptor': ['"WebGPUBindGroupDescriptor.h"'],
        'WebKit::WebGPU::BindGroupEntry': ['"WebGPUBindGroupEntry.h"'],
        'WebKit::WebGPU::BindGroupLayoutDescriptor': ['"WebGPUBindGroupLayoutDescriptor.h"'],
        'WebKit::WebGPU::BindGroupLayoutEntry': ['"WebGPUBindGroupLayoutEntry.h"'],
        'WebKit::WebGPU::BlendComponent': ['"WebGPUBlendComponent.h"'],
        'WebKit::WebGPU::BlendState': ['"WebGPUBlendState.h"'],
        'WebKit::WebGPU::BufferBinding': ['"WebGPUBufferBinding.h"'],
        'WebKit::WebGPU::BufferBindingLayout': ['"WebGPUBufferBindingLayout.h"'],
        'WebKit::WebGPU::BufferDescriptor': ['"WebGPUBufferDescriptor.h"'],
        'WebKit::WebGPU::CanvasConfiguration': ['"WebGPUCanvasConfiguration.h"'],
        'WebKit::WebGPU::Color': ['"WebGPUColor.h"'],
        'WebKit::WebGPU::ColorTargetState': ['"WebGPUColorTargetState.h"'],
        'WebKit::WebGPU::CommandBufferDescriptor': ['"WebGPUCommandBufferDescriptor.h"'],
        'WebKit::WebGPU::CommandEncoderDescriptor': ['"WebGPUCommandEncoderDescriptor.h"'],
        'WebKit::WebGPU::CompilationMessage': ['"WebGPUCompilationMessage.h"'],
        'WebKit::WebGPU::ComputePassDescriptor': ['"WebGPUComputePassDescriptor.h"'],
        'WebKit::WebGPU::ComputePassTimestampWrites': ['"WebGPUComputePassTimestampWrites.h"'],
        'WebKit::WebGPU::ComputePipelineDescriptor': ['"WebGPUComputePipelineDescriptor.h"'],
        'WebKit::WebGPU::DepthStencilState': ['"WebGPUDepthStencilState.h"'],
        'WebKit::WebGPU::DeviceDescriptor': ['"WebGPUDeviceDescriptor.h"'],
        'WebKit::WebGPU::Extent3D': ['"WebGPUExtent3D.h"'],
        'WebKit::WebGPU::ExternalTextureBindingLayout': ['"WebGPUExternalTextureBindingLayout.h"'],
        'WebKit::WebGPU::ExternalTextureDescriptor': ['"WebGPUExternalTextureDescriptor.h"'],
        'WebKit::WebGPU::FragmentState': ['"WebGPUFragmentState.h"'],
        'WebKit::WebGPU::ImageCopyBuffer': ['"WebGPUImageCopyBuffer.h"'],
        'WebKit::WebGPU::ImageCopyExternalImage': ['"WebGPUImageCopyExternalImage.h"'],
        'WebKit::WebGPU::ImageCopyExternalImageData': ['"WebGPUImageCopyExternalImage.h"'],
        'WebKit::WebGPU::ImageCopyExternalImageVideoSource': ['"WebGPUImageCopyExternalImage.h"'],
        'WebKit::WebGPU::ImageCopyTexture': ['"WebGPUImageCopyTexture.h"'],
        'WebKit::WebGPU::ImageCopyTextureTagged': ['"WebGPUImageCopyTextureTagged.h"'],
        'WebKit::WebGPU::ImageDataLayout': ['"WebGPUImageDataLayout.h"'],
        'WebKit::WebGPU::MultisampleState': ['"WebGPUMultisampleState.h"'],
        'WebKit::WebGPU::ObjectDescriptorBase': ['"WebGPUObjectDescriptorBase.h"'],
        'WebKit::WebGPU::Origin2D': ['"WebGPUOrigin2D.h"'],
        'WebKit::WebGPU::Origin3D': ['"WebGPUOrigin3D.h"'],
        'WebKit::WebGPU::PipelineDescriptorBase': ['"WebGPUPipelineDescriptorBase.h"'],
        'WebKit::WebGPU::PipelineLayoutDescriptor': ['"WebGPUPipelineLayoutDescriptor.h"'],
        'WebKit::WebGPU::PresentationContextDescriptor': ['"WebGPUPresentationContextDescriptor.h"'],
        'WebKit::WebGPU::PrimitiveState': ['"WebGPUPrimitiveState.h"'],
        'WebKit::WebGPU::ProgrammableStage': ['"WebGPUProgrammableStage.h"'],
        'WebKit::WebGPU::QuerySetDescriptor': ['"WebGPUQuerySetDescriptor.h"'],
        'WebKit::WebGPU::RenderBundleDescriptor': ['"WebGPURenderBundleDescriptor.h"'],
        'WebKit::WebGPU::RenderBundleEncoderDescriptor': ['"WebGPURenderBundleEncoderDescriptor.h"'],
        'WebKit::WebGPU::RenderPassColorAttachment': ['"WebGPURenderPassColorAttachment.h"'],
        'WebKit::WebGPU::RenderPassDepthStencilAttachment': ['"WebGPURenderPassDepthStencilAttachment.h"'],
        'WebKit::WebGPU::RenderPassDescriptor': ['"WebGPURenderPassDescriptor.h"'],
        'WebKit::WebGPU::RenderPassLayout': ['"WebGPURenderPassLayout.h"'],
        'WebKit::WebGPU::RenderPassTimestampWrites': ['"WebGPURenderPassTimestampWrites.h"'],
        'WebKit::WebGPU::RenderPipelineDescriptor': ['"WebGPURenderPipelineDescriptor.h"'],
        'WebKit::WebGPU::RequestAdapterOptions': ['"WebGPURequestAdapterOptions.h"'],
        'WebKit::WebGPU::SamplerBindingLayout': ['"WebGPUSamplerBindingLayout.h"'],
        'WebKit::WebGPU::SamplerDescriptor': ['"WebGPUSamplerDescriptor.h"'],
        'WebKit::WebGPU::ShaderModuleDescriptor': ['"WebGPUShaderModuleDescriptor.h"'],
        'WebKit::WebGPU::StencilFaceState': ['"WebGPUStencilFaceState.h"'],
        'WebKit::WebGPU::StorageTextureBindingLayout': ['"WebGPUStorageTextureBindingLayout.h"'],
        'WebKit::WebGPU::SupportedLimits': ['"WebGPUSupportedLimits.h"'],
        'WebKit::WebGPU::TextureBindingLayout': ['"WebGPUTextureBindingLayout.h"'],
        'WebKit::WebGPU::TextureDescriptor': ['"WebGPUTextureDescriptor.h"'],
        'WebKit::WebGPU::TextureViewDescriptor': ['"WebGPUTextureViewDescriptor.h"'],
        'WebKit::WebGPU::VertexAttribute': ['"WebGPUVertexAttribute.h"'],
        'WebKit::WebGPU::VertexBufferLayout': ['"WebGPUVertexBufferLayout.h"'],
        'WebKit::WebGPU::VertexState': ['"WebGPUVertexState.h"'],
        'WebKit::WebGPU::XREye': ['"WebGPUXREye.h"'],
        'WebKit::WebGPUAdapterIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUBindGroupIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUBindGroupLayoutIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUBufferIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUCommandBufferIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUCommandEncoderIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUCompositorIntegrationIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUComputePassEncoderIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUComputePipelineIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUDeviceIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUExternalTextureIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUPipelineLayoutIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUPresentationContextIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUQuerySetIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUQueueIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPURenderBundleIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPURenderBundleEncoderIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPURenderPassEncoderIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPURenderPipelineIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUSamplerIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUShaderModuleIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUTextureIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUTextureViewIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUXRBindingIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUXRProjectionLayerIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUXRSubImageIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebGPUXRViewIdentifier': ['"WebGPUIdentifier.h"'],
        'WebKit::WebJSBufferData': ['"WebUserContentControllerDataTypes.h"'],
        'WebKit::WebMouseEventSyntheticClickType': ['"WebMouseEvent.h"'],
        'WebKit::WebPushD::PushMessageForTesting': ['"PushMessageForTesting.h"'],
        'WebKit::WebPushD::WebPushDaemonConnectionConfiguration': ['"WebPushDaemonConnectionConfiguration.h"'],
        'WebKit::WebScriptMessageHandlerData': ['"WebUserContentControllerDataTypes.h"'],
        'WebKit::WebTransportSessionIdentifier': ['"WebTransportSession.h"'],
        'WebKit::WebCoreUserScriptData': ['"WebUserContentControllerDataTypes.h"'],
        'WebKit::WebCoreUserStyleSheetData': ['"WebUserContentControllerDataTypes.h"'],
        'WebKit::WebUserScriptData': ['"WebUserContentControllerDataTypes.h"'],
        'WebKit::WebUserStyleSheetData': ['"WebUserContentControllerDataTypes.h"'],
        'WTF::UnixFileDescriptor': ['<wtf/unix/UnixFileDescriptor.h>'],
        'WTF::SystemMemoryPressureStatus': ['<wtf/MemoryPressureHandler.h>'],
    }

    headers = []
    for header_info in header_infos_and_types['header_infos']:
        headers += header_info['headers']

    for type in header_infos_and_types['types']:
        if type.startswith("const "):
            type = type[6:]
        if type in special_cases:
            headers += special_cases[type]
            continue

        # The C++ API of WebGPU, which cannot be forward declared piecemeal.
        if type.startswith('::WebGPU::'):
            headers.append('<WebCore/WebGPUCppAPI.h>')
            continue

        if not for_implementation_file and type not in types_that_cannot_be_forward_declared():
            continue

        # We assume that we must include a header for a type iff it has a scope
        # resolution operator (::).
        split = type.split('::')
        if len(split) < 2:
            continue

        if split[0] == 'WebKit' or split[0] == 'IPC':
            headers.append('"%s.h"' % split[1])
        else:
            headers.append('<%s/%s.h>' % tuple(split[0:2]))

    return headers


def collect_header_conditions_for_receiver(receiver, header_conditions):
    type_conditions = {}
    for parameter in receiver.iterparameters():
        if not parameter.type in type_conditions:
            type_conditions[parameter.type] = []

        if not parameter.condition in type_conditions[parameter.type]:
            type_conditions[parameter.type].append(parameter.condition)

    if receiver.receiver_enabled_by:
        header_conditions['"SharedPreferencesForWebProcess.h"'] = [None]

    for parameter in receiver.iterparameters():
        type = parameter.type
        conditions = type_conditions[type]

        argument_encoder_headers = argument_coder_headers_for_type(type)
        if argument_encoder_headers:
            for header in argument_encoder_headers:
                if header not in header_conditions:
                    header_conditions[header] = []
                header_conditions[header].extend(conditions)

        type_headers = headers_for_type(type, True)
        for header in type_headers:
            if header not in header_conditions:
                header_conditions[header] = []
            header_conditions[header].extend(conditions)

    for message in receiver.messages:
        if message.enabled_by:
            header_conditions['"SharedPreferencesForWebProcess.h"'] = [None]
        if message.reply_parameters is not None:
            for reply_parameter in message.reply_parameters:
                type = reply_parameter.type
                argument_encoder_headers = argument_coder_headers_for_type(type)
                if argument_encoder_headers:
                    for header in argument_encoder_headers:
                        if header not in header_conditions:
                            header_conditions[header] = []
                        header_conditions[header].append(message.condition)

                type_headers = headers_for_type(type)
                for header in type_headers:
                    if header not in header_conditions:
                        header_conditions[header] = []
                    header_conditions[header].append(message.condition)

    return header_conditions


def generate_header_includes_from_conditions(header_conditions):
    result = []
    # FIXME(https://bugs.webkit.org/show_bug.cgi?id=241854): NOLINT due to order not as WebKit expects.
    for header in sorted(header_conditions):
        if header_conditions[header] and not None in header_conditions[header]:
            result.append('#if %s\n' % ' || '.join(sorted(set(header_conditions[header]))))
            result += ['#include %s // NOLINT\n' % header]
            result.append('#endif\n')
        else:
            result += ['#include %s // NOLINT\n' % header]
    return result


PROCESS_NAME_PREDICATES = {
    "UI": "!isInAuxiliaryProcess()",
    "Networking": "isInNetworkProcess()",
    "GPU": "isInGPUProcess()",
    "WebContent": "isInWebProcess()",
    "Model": "isInModelProcess()",
}


def generate_dispatched_for_x(dispatched_x, spacing='    '):
    if not dispatched_x:
        return []
    predicates = [PROCESS_NAME_PREDICATES[name] for name in dispatched_x.split('|') if name in PROCESS_NAME_PREDICATES]
    if not predicates:
        return []
    return ['%sASSERT(%s);\n' % (spacing, ' || '.join(predicates))]


def process_name_enumerator(dispatched_x):
    if not dispatched_x or '|' in dispatched_x:
        return "Unknown"
    return dispatched_x


def generate_target_and_enabled_by_statements(receiver, messages):
    enabled_by = receiver.receiver_enabled_by
    enabled_by_conjunction = receiver.receiver_enabled_by_conjunction
    needs_shared_preferences = bool(enabled_by) or any([message.enabled_by for message in messages])
    connection_argument = 'connection' if receiver.shared_preferences_needs_connection else ''

    def append_swift_statements(result):
        result.append('    auto target = getMessageTarget();\n')
        if receiver.has_attribute(STREAM_ATTRIBUTE):
            # Stream receivers hold the target weakly and dispatch off the main thread, so a null
            # target is a benign teardown race that must not crash the process. Mark the message
            # invalid, which tears the stream connection down cleanly.
            result.append('    if (!target) {\n')
            result.append('        decoder.markInvalid();\n')
            result.append('        return;\n')
            result.append('    }\n')
        else:
            # If target is a nullptr, this means the Swift message receiver has been destroyed.
            # This makes no sense, since that Swift message receiver owns this class, the C++
            # message forwarder, so we should also have been destroyed. If this happens,
            # something somewhere is keeping an unexpected reference alive.
            # In debug builds, crash. In release builds, attempt to survive by behaving as if
            # corrupted data was received from the sender.
            result.append('    if (!target) {\n')
            result.append('        FATAL("Something is keeping a reference to the message forwarder");\n')
            result.append('        decoder.markInvalid();\n')
            result.append('        return;\n')
            result.append('    }\n')
        if needs_shared_preferences:
            result.append('    auto sharedPreferences = target->sharedPreferencesForWebProcess(%s);\n' % connection_argument)

    def append_cpp_statements(result):
        result.append('    auto sharedPreferences = sharedPreferencesForWebProcess(%s);\n' % connection_argument)

    result = []
    if_swift_enabled(receiver, result, append_swift_statements, append_cpp_statements if needs_shared_preferences else None)
    if needs_shared_preferences:
        result.append('    UNUSED_VARIABLE(sharedPreferences);\n')
    if enabled_by:
        runtime_enablement = generate_enabled_by(receiver, enabled_by, enabled_by_conjunction)
        result += [
            '    if (!sharedPreferences || !%s) {\n' % ('(%s)' % runtime_enablement if len(enabled_by) > 1 else runtime_enablement),
            '        RELEASE_LOG_ERROR(IPC, "Message %s received by a disabled message receiver %s", IPC::description(decoder.messageName()));\n' % ('%s', receiver.name),
            '        decoder.markInvalid();\n',
            '        return;\n',
            '    }\n',
        ]
    return result


def generate_message_handler(receiver):
    header_conditions = {
        '"%s"' % messages_header_filename(receiver): [None],
        '"HandleMessage.h"': [None],
        '"Decoder.h"': [None],
    }

    collect_header_conditions_for_receiver(receiver, header_conditions)

    # When its flag is on, a Swift receiver is a Swift class, which has no C++ header and dispatches in Swift.
    cpp_dispatch_condition = '!ENABLE(%s)' % receiver.swift_ipc_enabled_by if receiver.is_swift_ipc_receiver() else None

    result = []

    result.append(_license_header)
    result.append('\n')
    result.append('#include "config.h"\n')

    if cpp_dispatch_condition:
        # With the flag on and no Swift IPC, neither language would dispatch this receiver's messages.
        result.append('#if ENABLE(%s) && !ENABLE(SWIFT_IPC)\n' % receiver.swift_ipc_enabled_by)
        result.append('#error "ENABLE(%s) needs ENABLE(SWIFT_IPC)"\n' % receiver.swift_ipc_enabled_by)
        result.append('#endif\n')

    if receiver.condition:
        result.append('#if %s\n' % receiver.condition)

    if receiver.receiver_name:
        result.append('#include "%s.h"\n\n' % receiver.receiver_name)
    elif cpp_dispatch_condition:
        result.append('#if %s\n' % cpp_dispatch_condition)
        result.append('#include "%s.h"\n\n' % receiver.name)
        result.append('#endif // %s\n' % cpp_dispatch_condition)
    else:
        if_swift_enabled(receiver, result, lambda x: x.append('#include "%s.h" // NOLINT\n' % 'Shared/WebKit-Swift'), lambda x: x.append('#include "%s.h"\n\n' % receiver.name))
    result += generate_header_includes_from_conditions(header_conditions)
    result.append('\n')

    result.append('#if ENABLE(IPC_TESTING_API)\n')
    result.append('#include "JSIPCBinding.h"\n')
    result.append("#endif\n\n")

    result.append('namespace %s {\n\n' % receiver.namespace)

    if cpp_dispatch_condition:
        result.append('#if %s\n' % cpp_dispatch_condition)

    async_messages = []
    sync_messages = []
    for message in receiver.messages:
        if message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
            sync_messages.append(message)
        else:
            async_messages.append(message)

    def collect_message_statements(messages, message_statement_function):
        result = []
        for condition, messages in itertools.groupby(messages, lambda m: m.condition):
            if condition:
                result.append('#if %s\n' % condition)
            for message in messages:
                if not message.is_async_reply:
                    result += message_statement_function(receiver, message)
            if condition:
                result.append('#endif\n')
        return result

    async_message_statements = collect_message_statements(async_messages, async_message_statement)
    sync_message_statements = collect_message_statements(sync_messages, sync_message_statement)

    def append_with_potentially_swiftified_classname(receiver, result, pattern):
        classname = receiver.name
        if_swift_enabled(receiver, result, lambda x: x.append(pattern % (classname + 'MessageForwarder')), lambda x: x.append(pattern % (classname)))

    if receiver.has_attribute(STREAM_ATTRIBUTE):
        append_with_potentially_swiftified_classname(receiver, result, 'void %s::didReceiveStreamMessage(IPC::StreamServerConnection& connection, IPC::Decoder& decoder)\n')
        result.append('{\n')
        assert not receiver.has_attribute(WANTS_DISPATCH_MESSAGE_ATTRIBUTE)
        assert not receiver.has_attribute(WANTS_ASYNC_DISPATCH_MESSAGE_ATTRIBUTE)
        result += generate_target_and_enabled_by_statements(receiver, receiver.messages)
        result += async_message_statements
        result += sync_message_statements
        if (receiver.superclass):
            result.append('    %s::didReceiveStreamMessage(connection, decoder);\n' % (receiver.superclass))
        else:
            result.append('    RELEASE_LOG_ERROR(IPC, "Unhandled stream message %s (%u) to %" PRIu64, IPC::description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());\n')
            result.append('    decoder.markInvalid();\n')
        result.append('}\n')
    else:
        if receiver.receiver_name:
            result.append('void %s::didReceiveMessageWithReceiverName(IPC::Connection& connection, IPC::Decoder& decoder)\n' % receiver.receiver_name)
        elif receiver.has_attribute(NOT_USING_IPC_CONNECTION_ATTRIBUTE):
            append_with_potentially_swiftified_classname(receiver, result, 'void %s::didReceiveMessageWithReplyHandler(IPC::Decoder& decoder, Function<void(UniqueRef<IPC::Encoder>&&)>&& replyHandler)\n')
        else:
            append_with_potentially_swiftified_classname(receiver, result, 'void %s::didReceiveMessage(IPC::Connection& connection, IPC::Decoder& decoder)\n')
        result.append('{\n')
        result += generate_target_and_enabled_by_statements(receiver, async_messages)
        result += async_message_statements
        if receiver.has_attribute(WANTS_DISPATCH_MESSAGE_ATTRIBUTE) or receiver.has_attribute(WANTS_ASYNC_DISPATCH_MESSAGE_ATTRIBUTE):
            result.append('    if (dispatchMessage(connection, decoder))\n')
            result.append('        return;\n')
        if (receiver.superclass):
            result.append('    %s::didReceiveMessage(connection, decoder);\n' % (receiver.superclass))
        else:
            if not receiver.has_attribute(NOT_USING_IPC_CONNECTION_ATTRIBUTE):
                result.append('    UNUSED_PARAM(connection);\n')
            result.append('    RELEASE_LOG_ERROR(IPC, "Unhandled message %s (%u) to %" PRIu64, IPC::description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());\n')
            result.append('    decoder.markInvalid();\n')
        result.append('}\n')

    if not receiver.has_attribute(STREAM_ATTRIBUTE) and (sync_messages or receiver.has_attribute(WANTS_DISPATCH_MESSAGE_ATTRIBUTE)):
        result.append('\n')
        append_with_potentially_swiftified_classname(receiver, result, 'void %s::didReceiveSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)\n')
        result.append('{\n')
        result += generate_dispatched_for_x(receiver.receiver_dispatched_to)
        result += generate_target_and_enabled_by_statements(receiver, sync_messages)
        result += sync_message_statements
        if receiver.has_attribute(WANTS_DISPATCH_MESSAGE_ATTRIBUTE):
            result.append('    if (dispatchSyncMessage(connection, decoder, replyEncoder))\n')
            result.append('        return;\n')
        if (receiver.superclass):
            result.append('    %s::didReceiveSyncMessage(connection, decoder, replyEncoder);\n' % (receiver.superclass))
        else:
            if not receiver.has_attribute(NOT_USING_IPC_CONNECTION_ATTRIBUTE):
                result.append('    UNUSED_PARAM(connection);\n')
            result.append('    UNUSED_PARAM(replyEncoder);\n')
            result.append('    RELEASE_LOG_ERROR(IPC, "Unhandled synchronous message %s (%u) to %" PRIu64, description(decoder.messageName()), static_cast<unsigned>(decoder.messageName()), decoder.destinationID());\n')
            result.append('    decoder.markInvalid();\n')
        result.append('}\n')

    if cpp_dispatch_condition:
        result.append('#endif // %s\n' % cpp_dispatch_condition)

    def append_swift_message_forwarder_methods(result):
        class_name = receiver.name
        weak_ref_class = class_name + 'WeakRef'
        forwarder_class = receiver.name + 'MessageForwarder'

        result.append('\n')
        # Workaround for rdar://163107752
        result.append('static std::unique_ptr<%s> make%sWeakRefUniquePtr(%s* WTF_NONNULL handler)\n' % (weak_ref_class, class_name, weak_ref_class))
        result.append('{\n')
        result.append('    auto newRef = _impl::_impl_%s::makeRetained(handler);\n' % (weak_ref_class))
        result.append('    return WTF::makeUniqueWithoutFastMallocCheck<%s>(newRef);\n' % (weak_ref_class))
        result.append('}\n')
        result.append('\n')

        result.append('%s::%s(%s* WTF_NONNULL target)\n' % (forwarder_class, forwarder_class, weak_ref_class))
        result.append('    : m_handler(make%sWeakRefUniquePtr(target))\n' % (class_name))
        result.append('{\n')
        result.append('}\n')
        result.append('\n')

        result.append('std::unique_ptr<%s> %s::getMessageTarget()\n' % (class_name, forwarder_class))
        result.append('{\n')
        result.append('    auto target = m_handler->getMessageTarget();\n')
        result.append('    if (target)\n')
        result.append('        return WTF::makeUniqueWithoutFastMallocCheck<%s>(target.get());\n' % (class_name))
        result.append('    return nullptr;\n')
        result.append('}\n')
        result.append('\n')

        result.append('%s::~%s()\n' % (forwarder_class, forwarder_class))
        result.append('{\n')
        result.append('}\n')
        result.append('\n')

    if_swift_enabled(receiver, result, append_swift_message_forwarder_methods, None)

    result.append('\n')
    result.append('} // namespace WebKit\n')

    def append_complete_with_default_reply_definitions(result):
        reply_messages = messages_with_completion_handlers(receiver)
        if not reply_messages:
            return
        result.append('\n')
        result.append('namespace CompletionHandlers {\nnamespace %s {\n\n' % receiver.name)
        result.append('\n\n'.join([message_to_complete_with_default_reply_definition(receiver, x) for x in messages_with_distinct_reply_types(receiver)]))
        for message in messages_with_distinct_primitive_reply_types(receiver):
            result.append('\n\n%s' % message_to_complete_definition(receiver, message))
        result.append('\n\n')
        result.append('} // namespace %s\n} // namespace CompletionHandlers\n' % receiver.name)
    if_swift_enabled(receiver, result, append_complete_with_default_reply_definitions, None)

    result.append('\n')
    result.append('#if ENABLE(IPC_TESTING_API)\n')
    result.append('\n')
    result.append('namespace IPC {\n')
    result.append('\n')
    for condition, messages in itertools.groupby(receiver.messages, lambda m: m.condition):
        if condition:
            result.append('#if %s\n' % condition)
        for message in messages:
            result.append('template<> std::optional<JSC::JSValue> jsValueForDecodedMessage<MessageName::%s_%s>(JSC::JSGlobalObject* globalObject, Decoder& decoder)\n' % (receiver.name, message.name))
            result.append('{\n')
            result.append('    return jsValueForDecodedArguments<Messages::%s::%s::%s>(globalObject, decoder);\n' % (receiver.name, message.name, 'Arguments'))
            result.append('}\n')
            has_reply = message.reply_parameters is not None
            if has_reply:
                result.append('template<> std::optional<JSC::JSValue> jsValueForDecodedMessageReply<MessageName::%s_%s>(JSC::JSGlobalObject* globalObject, Decoder& decoder)\n' % (receiver.name, message.name))
                result.append('{\n')
                result.append('    return jsValueForDecodedArguments<Messages::%s::%s::%s>(globalObject, decoder);\n' % (receiver.name, message.name, 'ReplyArguments'))
                result.append('}\n')
        if condition:
            result.append('#endif\n')
    result.append('\n')
    result.append('}\n')
    result.append('\n')
    result.append('#endif\n')
    result.append('\n')

    if receiver.condition:
        result.append('\n')
        result.append('#endif // %s\n' % receiver.condition)

    return ''.join(result)


def block_to_line_comments(block_comment):
    lines = block_comment.strip().split('\n')
    result = []

    for line in lines:
        line = line.strip()
        if line.startswith('/*'):
            line = line[2:].lstrip()
        if line.endswith('*/'):
            line = line[:-2].rstrip()
        if line.startswith('*'):
            line = line[1:].lstrip()
        if line:
            result.append(f"// {line}")
        else:
            result.append("//")
    return '\n'.join(result)


def convert_enable_macros_to_swift_syntax(condition):
    return re.sub(r'ENABLE\(([^)]+)\)', r'ENABLE_\1', condition)


def generate_swift_message_handler(receiver):
    assert (receiver.swift_receiver or receiver.swift_receiver_build_enabled_by)
    result = []
    result.append(block_to_line_comments(_license_header))
    result.append('\n')
    result.append('\n')
    if receiver.condition:
        result.append('#if %s\n' % convert_enable_macros_to_swift_syntax(receiver.condition))
    if receiver.swift_receiver_build_enabled_by:
        result.append('#if ENABLE_%s\n' % (receiver.swift_receiver_build_enabled_by))
    result.append('import WebKit_Internal\n')
    if receiver.condition:
        result.append('#endif\n')
    if receiver.swift_receiver_build_enabled_by:
        result.append('#endif\n')
    result.append('\n')

    class_name = receiver.name
    message_forwarder_class = class_name + 'MessageForwarder'
    ref_message_forwarder_class = 'Ref' + message_forwarder_class
    weak_ref_class = class_name + 'WeakRef'

    if receiver.condition:
        result.append('#if %s\n' % convert_enable_macros_to_swift_syntax(receiver.condition))
    if receiver.swift_receiver_build_enabled_by:
        result.append('#if ENABLE_%s\n' % (receiver.swift_receiver_build_enabled_by))

    result.append('// Safety: target is only written in init, assumeIsolated asserts the main thread, and weak loads are atomic in the Swift runtime\n')
    result.append('@_expose(Cxx)\n')
    result.append('final class %s: @unchecked Sendable {\n' % (weak_ref_class))
    result.append('    private weak var target: %s?\n' % (class_name))
    result.append('    init(target: %s) {\n' % (class_name))
    result.append('        self.target = target\n')
    result.append('    }\n')
    result.append('\n')
    # @used ensures these are retained even with -O -wmo: rdar://179098545
    result.append('    @used\n')
    result.append('    func getMessageTarget() -> %s? {\n' % (class_name))
    result.append('        target\n')
    result.append('    }\n')

    # A Swift handler cannot throw across the C++ boundary - swiftc will not represent a throwing
    # function in C++ at all - so IPC dispatch is pointed at one of these instead. Each catches a
    # failed message check on the handler's behalf, and supplies the reply if the message has one.
    for message in receiver.messages:
        if not generates_swift_trampoline(receiver, message):
            continue

        connection_type = 'IPC.StreamServerConnection' if receiver.has_attribute(STREAM_ATTRIBUTE) else 'IPC.Connection'
        # A message that takes Swift types is decoded here, from a decoder C++ lends for the duration of
        # this call, and its reply is encoded by the Invocation. Returning false tells C++ that the
        # arguments were malformed.
        takes_swift_types = receiver.takes_swift_types(message)
        has_reply = message.reply_parameters is not None
        # `sending` rather than marking these types Sendable: C++ hands each value to dispatch and
        # does not use it again, which is a far narrower claim than the type being safe to share.
        parameters = ['connection: sending %s' % connection_type]
        arguments = ['connection: connection']
        decoded_parameters = []
        for parameter in message.parameters:
            if takes_swift_types:
                decoded_parameters.append((parameter.name,) + swift_types.swift_type_and_coder(parameter.type))
            else:
                parameters.append('%s: sending %s' % (parameter.name, swift_type_name(parameter.type)))
            arguments.append('%s: %s' % (parameter.name, parameter.name))
        if takes_swift_types:
            parameters.append('decoder: inout IPC.SwiftDecoder')
            if has_reply:
                parameters.append('replyEncoder: sending IPC.SwiftReplyEncoder')
        elif has_reply:
            parameters.append('completionHandler: sending CompletionHandlers.%s.%sCompletionHandler' % (receiver.name, message.name))

        # Any handler may be async: .messages.in cannot say, and even a Synchronous reply may be sent
        # after dispatch returns, since handleMessageSynchronous moves the reply encoder into the
        # completion handler. Handlers are isolated to the main actor, so dispatch enters it with
        # assumeIsolated, which also asserts that IPC really did dispatch us on the main thread, and
        # runs the handler in a Task which starts inline, so it stays in order with C++-handled
        # messages, and which inherits that isolation, so it stays on the main thread. The work
        # lives in an async method rather than the Task's closure: a typed `catch` inside the closure
        # widens to `any Error`, and spelling the type makes the closure throwing, which
        # -Werror NoUseUnstructuredThrowingTask rejects.
        # FIXME(rdar://189495426): store arguments in an Invocation class to work around Windows tail
        # call problem.
        invocation_class = '%sInvocation' % message.name
        if takes_swift_types:
            stored = ['target: %s' % class_name, 'connection: %s' % connection_type]
            stored += ['%s: %s' % (name, swift_type) for name, swift_type, _ in decoded_parameters]
            if has_reply:
                stored.append('replyEncoder: IPC.SwiftReplyEncoder')
        else:
            stored = ['target: %s' % class_name] + [p.replace(': sending ', ': ') for p in parameters]
        stored_names = [p.split(':')[0] for p in stored]

        result.append('\n')
        result.append('    @used\n')
        result.append('    func dispatch%s(\n' % message.name)
        result.append(',\n'.join(['        %s' % parameter for parameter in parameters]))
        result.append('\n    ) -> Bool {\n' if takes_swift_types else '\n    ) {\n')
        if decoded_parameters:
            for name, swift_type, _ in decoded_parameters:
                result.append('        let %s: %s\n' % (name, swift_type))
            result.append('        do {\n')
            for name, _, coder in decoded_parameters:
                result.append('            %s = try %s.decode(from: &decoder)\n' % (name, coder))
            result.append('        } catch {\n')
            result.append('            return false\n')
            result.append('        }\n')
        result.append('        MainActor.assumeIsolated {\n')
        result.append('            guard let target else {\n')
        result.append('                return\n')
        result.append('            }\n')
        result.append('            Task.immediateOnMainActor {\n')
        result.append('                await %s(\n' % invocation_class)
        result.append(',\n'.join(['                    %s: %s' % (name, name) for name in stored_names]))
        result.append('\n                )\n')
        result.append('                .run()\n')
        result.append('            }\n')
        result.append('        }\n')
        if takes_swift_types:
            result.append('        return true\n')
        result.append('    }\n')

        result.append('\n')
        result.append('    private final class %s {\n' % invocation_class)
        for parameter in stored:
            result.append('        private let %s\n' % parameter)
        result.append('\n')
        result.append('        init(\n')
        result.append(',\n'.join(['            %s' % parameter for parameter in stored]))
        result.append('\n        ) {\n')
        for name in stored_names:
            result.append('            self.%s = %s\n' % (name, name))
        result.append('        }\n')
        result.append('\n')
        result.append('        @MainActor\n')
        result.append('        func run() async {\n')
        base = '            '
        result.append('%sdo {\n' % base)
        assignment = 'let reply = ' if message.reply_parameters else ''
        call = ['%stry await mayThrowInvalidMessage(' % assignment]
        call.append('    target.%s(' % handler_function_name(message))
        call.append(',\n'.join(['        %s' % argument for argument in arguments]))
        call.append('    )')
        call.append(')')
        for line in call:
            result.append('\n'.join(['%s    %s' % (base, part) for part in line.split('\n')]))
            result.append('\n')
        reply_statements = []
        cancel_statements = []
        if takes_swift_types and has_reply:
            reply_statements = swift_reply_encoding_statements(message, 'reply', 'replyEncoder') + ['replyEncoder.send()']
            cancel_statements = ['replyEncoder.cancel()']
        elif has_reply:
            reply_statements = [swift_reply_completion_call(receiver, message, 'reply')]
            cancel_statements = ['CompletionHandlers.%s.completeWithDefaultReply(completionHandler)' % receiver.name]
        for statement in reply_statements:
            result.append('%s    %s\n' % (base, statement))
        result.append('%s} catch {\n' % base)
        result.append('%s    markMessageInvalid(error, on: connection)\n' % base)
        for statement in cancel_statements:
            result.append('%s    %s\n' % (base, statement))
        result.append('%s}\n' % base)
        result.append('        }\n')
        result.append('    }\n')

    result.append('}\n')
    result.append('\n')
    result.append('extension WebKit.%s {\n' % (message_forwarder_class))
    result.append('    static func create(target: %s) -> %s {\n' % (class_name, ref_message_forwarder_class))
    result.append('        let weakRefContainer = %s(target: target)\n' % (weak_ref_class))
    result.append('        // Safety: we\'re creating a pointer which will immediately be stored in a\n')
    result.append('        // proper ref-counted reference on the C++ side before this call returns.\n')
    result.append('        // Workaround for rdar://163107752.\n')
    result.append('        return unsafe WebKit.%s.createFromWeak(\n' % (message_forwarder_class))
    result.append('            OpaquePointer(\n')
    result.append('                Unmanaged.passRetained(weakRefContainer).toOpaque()\n')
    result.append('            )\n')
    result.append('        )\n')
    result.append('    }\n')
    result.append('}\n')

    if receiver.condition:
        result.append('#endif\n')
    if receiver.swift_receiver_build_enabled_by:
        result.append('#endif\n')


    return ''.join(result)


# The names that generated message types write unqualified, which a message type of the same name would hide from them: WTF for WTF.String, and never String.
_SWIFT_IPC_MESSAGE_TYPE_VOCABULARY = swift_types.SWIFT_IPC_STANDARD_TYPE_NAMES | frozenset([
    'Void', 'Never', swift_types.SWIFT_IPC_CODERS_NAMESPACE, swift_types.SWIFT_TYPES_NAMESPACE, swift_types.SWIFT_WTF_NAMESPACE, 'IPCConnection', 'IPCDecoder',
    'IPCDecodingFailure', 'IPCEncoder', 'IPCHandlerError', 'IPCMessageName', 'IPCMessageWithReply', 'IPCMessageWithoutReply', 'IPCSynchronousMessage',
])

# Messages.Type and Messages.Protocol are metatypes, the handler of Self would be self.self, and that of Message would be self.message beside the dispatch's parameter, message.
_SWIFT_IPC_RESERVED_MESSAGE_NAMES = frozenset(['Type', 'Protocol', 'Self', 'self', 'Message', 'message']) | _SWIFT_IPC_MESSAGE_TYPE_VOCABULARY

# The decoding initializer's parameter, a parameter that would hide self, and names message types write in expressions.
_SWIFT_IPC_RESERVED_PARAMETER_NAMES = frozenset(['decoder', 'self', swift_types.SWIFT_IPC_CODERS_NAMESPACE, 'IPCMessageName'])


def _swift_ipc_description(receiver, message=None):
    return '%s::%s' % (receiver.name, message.name) if message else receiver.name


def _swift_ipc_condition(receiver, condition, message=None):
    try:
        return swift_types.swift_condition(condition)
    except swift_types.UnmappableSwiftCondition as error:
        raise Exception('ERROR: %s: %s' % (_swift_ipc_description(receiver, message), error))


def _swift_ipc_file_conditions(receiver, enabled_by=None):
    """SWIFT_IPC_FILE_CONDITIONS, with ENABLE_<enabled_by> in place of ENABLE_SWIFT_IPC if given, then the receiver's condition."""
    compiler_condition, feature_condition = swift_types.SWIFT_IPC_FILE_CONDITIONS
    conditions = [compiler_condition, 'ENABLE_%s' % enabled_by if enabled_by else feature_condition]
    if receiver.condition:
        conditions.append(_swift_ipc_condition(receiver, receiver.condition))
    return conditions


def _swift_ipc_file(conditions, body):
    result = [block_to_line_comments(_license_header), '\n\n']
    result += ['#if %s\n' % condition for condition in conditions]
    result.append('\n')
    # Inside the conditions, so that a file whose code is compiled out needs no module.
    imports = swift_types.swift_ipc_import_lines(''.join(body).splitlines())
    if imports:
        result += ['%s\n' % line for line in imports] + ['\n']
    result += body
    result.append('\n')
    result += ['#endif\n'] * len(conditions)
    return ''.join(result)


def _swift_ipc_message_number(receiver, message, numbers, enumerator_suffix=''):
    enumerator = '%s_%s%s' % (receiver.name, message.name, enumerator_suffix)
    if enumerator not in numbers:
        raise Exception('ERROR: %s: there is no number for MessageName::%s: number the messages of the global model, from model.generate_global_model()' % (_swift_ipc_description(receiver, message), enumerator))
    return numbers[enumerator]


def _swift_ipc_arguments(parameters):
    """(name, Swift type, IPCWire coder) for each parameter."""
    return [(parameter.name,) + swift_types.swift_ipc_type_and_coder(parameter.type) for parameter in parameters]


def _swift_ipc_reply_type(replies):
    if not replies:
        return 'Void'
    if len(replies) == 1:
        return replies[0][1]
    return '(%s)' % ', '.join('%s: %s' % (swift_types.swift_ipc_name(name), swift_type) for name, swift_type, _ in replies)


# A synchronous stream message replies through the stream's buffer, unless its reply is NotStreamEncodableReply.
def _swift_ipc_handler_cannot_suspend(receiver, message):
    return receiver.has_attribute(STREAM_ATTRIBUTE) and message.has_attribute(SYNCHRONOUS_ATTRIBUTE) and not message.has_attribute(NOT_STREAM_ENCODABLE_REPLY_ATTRIBUTE)


def _enforce_swift_ipc_message_constraints(receiver, message):
    description = _swift_ipc_description(receiver, message)
    if len([other for other in receiver.messages if other.name == message.name]) > 1:
        raise Exception('ERROR: %s: a Swift IPC message can be declared only once, so that its arguments cannot depend on a condition' % description)
    if message.name in _SWIFT_IPC_RESERVED_MESSAGE_NAMES:
        raise Exception("ERROR: %s: a Swift IPC message cannot be named '%s'" % (description, message.name))
    for parameter in message.parameters:
        if parameter.name in _SWIFT_IPC_RESERVED_PARAMETER_NAMES:
            raise Exception("ERROR: %s: a Swift IPC message cannot have a parameter named '%s'" % (description, parameter.name))
    if message.has_attribute(SYNCHRONOUS_ATTRIBUTE) and message.reply_parameters is None:
        raise Exception("ERROR: %s: a Swift IPC message that is 'Synchronous' needs a reply" % description)


def _swift_ipc_list(indentation, prefix, elements, suffix=''):
    return ''.join('%s\n' % line for line in swift_types.swift_wrapped_list(indentation, prefix, elements, suffix))


def _swift_ipc_binding(handler_type, argument_count):
    """The two functions that make a handler of handler_type out of a receiver's method, which may take the connection first.

    Equally generic, because Swift would otherwise prefer one of them, and with it one of two methods that have a
    handler's name. As it is, two plain or two async ones are ambiguous; a plain one is still preferred to an async one."""
    arguments = ['connection'] + ['$%d' % index for index in range(argument_count)]
    return '''\
        static func bind<Transport>(_ handler: @escaping {handler}, to _: IPCConnection<Transport>) -> {handler} {{
            handler
        }}

        static func bind<Transport>(
            _ handler: @escaping {handler}WithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> {handler} {{
{closure}        }}
'''.format(handler=handler_type, closure=_swift_ipc_closure('            ', 'try await handler' if handler_type == 'AsyncHandler' else 'try handler', arguments))


def _swift_ipc_closure(indentation, function, arguments):
    line = '%s{ %s(%s) }' % (indentation, function, ', '.join(arguments))
    if len(line) <= swift_types.SWIFT_LINE_LENGTH:
        return '%s\n' % line
    return '%s{\n%s%s}\n' % (indentation, _swift_ipc_list(indentation + '    ', function, arguments), indentation)


def _swift_ipc_message_type(receiver, message, numbers):
    _enforce_swift_ipc_message_constraints(receiver, message)
    arguments = _swift_ipc_arguments(message.parameters)
    replies = _swift_ipc_arguments(message.reply_parameters) if message.reply_parameters is not None else None
    if replies is None:
        protocol = 'IPCMessageWithoutReply'
    elif message.has_attribute(SYNCHRONOUS_ATTRIBUTE):
        protocol = 'IPCSynchronousMessage'
    else:
        protocol = 'IPCMessageWithReply'
    names = [swift_types.swift_ipc_name(name) for name, _, _ in arguments]
    argument_types = [swift_type for _, swift_type, _ in arguments]
    call = ['self.%s' % name for name in names]
    cannot_suspend = _swift_ipc_handler_cannot_suspend(receiver, message)

    result = []
    result.append('    struct %s: %s {\n' % (swift_types.swift_ipc_name(message.name), protocol))
    result.append('        static var name: IPCMessageName { IPCMessageName(rawValue: %d) }\n' % _swift_ipc_message_number(receiver, message, numbers))
    if protocol == 'IPCSynchronousMessage' and receiver.has_attribute(STREAM_ATTRIBUTE):
        result.append('        static var isReplyStreamEncodable: Bool { %s }\n' % ('false' if message.has_attribute(NOT_STREAM_ENCODABLE_REPLY_ATTRIBUTE) else 'true'))
    if protocol == 'IPCMessageWithReply':
        result.append('        static var replyName: IPCMessageName { IPCMessageName(rawValue: %d) }\n' % _swift_ipc_message_number(receiver, message, numbers, 'Reply'))
    if replies and len(replies) > 1:
        result.append(_swift_ipc_list('        ', 'typealias Reply = ', ['%s: %s' % (swift_types.swift_ipc_name(name), swift_type) for name, swift_type, _ in replies]))
    else:
        result.append('        typealias Reply = %s\n' % _swift_ipc_reply_type(replies))
    result.append(_swift_ipc_list('        ', 'typealias Handler = ', argument_types, ' throws(IPCHandlerError) -> Reply'))
    result.append(_swift_ipc_list('        ', 'typealias HandlerWithConnection<Connection> = ', ['Connection'] + argument_types, ' throws(IPCHandlerError) -> Reply'))
    if cannot_suspend:
        result.append("        // The reply is written into the stream's buffer before dispatch returns, so the handler cannot suspend.\n")
        result.append('        typealias AsyncHandler = Never\n')
    else:
        result.append(_swift_ipc_list('        ', 'typealias AsyncHandler = ', argument_types, ' async throws(IPCHandlerError) -> Reply'))
        result.append(_swift_ipc_list('        ', 'typealias AsyncHandlerWithConnection<Connection> = ', ['Connection'] + argument_types, ' async throws(IPCHandlerError) -> Reply'))
    result.append('\n')
    for name, swift_type in zip(names, argument_types):
        result.append('        var %s: %s\n' % (name, swift_type))
    if arguments:
        result.append('\n')
    result.append(_swift_ipc_list('        ', 'init', ['%s: %s' % (name, swift_type) for name, swift_type in zip(names, argument_types)], ' {'))
    for name in names:
        result.append('            self.%s = %s\n' % (name, name))
    result.append('        }\n')
    result.append('\n')
    result.append('        init(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) {\n')
    for name, (_, _, coder) in zip(names, arguments):
        result.append('            let %s = try %s.decode(from: &decoder)\n' % (name, coder))
    result.append(_swift_ipc_list('            ', 'self.init', ['%s: %s' % (swift_types.swift_ipc_name(argument[0], as_label=True), name) for name, argument in zip(names, arguments)]))
    result.append('        }\n')
    result.append('\n')
    result.append('        borrowing func encode(to encoder: inout IPCEncoder) {\n')
    for name, (_, _, coder) in zip(names, arguments):
        result.append('            %s.encode(self.%s, to: &encoder)\n' % (coder, name))
    result.append('        }\n')
    result.append('\n')
    result.append('        consuming func apply(_ handler: Handler) throws(IPCHandlerError) -> Reply {\n')
    result.append(_swift_ipc_list('            ', 'try handler', call))
    result.append('        }\n')
    result.append('\n')
    if cannot_suspend:
        result.append('        consuming func apply(_ handler: Never) async throws(IPCHandlerError) -> Reply {}\n')
    else:
        result.append('        consuming func apply(_ handler: AsyncHandler) async throws(IPCHandlerError) -> Reply {\n')
        result.append(_swift_ipc_list('            ', 'try await handler', call))
        result.append('        }\n')
    for handler_type in ('Handler',) if cannot_suspend else ('Handler', 'AsyncHandler'):
        result.append('\n')
        result.append(_swift_ipc_binding(handler_type, len(arguments)))
    if replies is not None:
        result.append('\n')
        result.append('        static func encodeReply(_ reply: consuming Reply, to encoder: inout IPCEncoder) {\n')
        if len(replies) == 1:
            result.append('            %s.encode(reply, to: &encoder)\n' % replies[0][2])
        else:
            for name, _, coder in replies:
                result.append('            %s.encode(reply.%s, to: &encoder)\n' % (coder, swift_types.swift_ipc_name(name)))
        result.append('        }\n')
        result.append('\n')
        result.append('        static func decodeReply(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> Reply {\n')
        if len(replies) == 1:
            result.append('            try %s.decode(from: &decoder)\n' % replies[0][2])
        elif replies:
            result.append(_swift_ipc_list('            ', '', ['%s: try %s.decode(from: &decoder)' % (swift_types.swift_ipc_name(name, as_label=True), coder) for name, _, coder in replies]))
        result.append('        }\n')
    result.append('    }\n')
    return ''.join(result)


def generate_swift_ipc_messages(receiver, numbers):
    """<Receiver>Messages.swift: a type for each message, which Swift senders and receivers share.

    numbers is get_message_numbers() of the global model."""
    assert receiver.swift_ipc_messages
    receiver.enforce_swift_ipc_argument_types()
    # The message types describe the wire, so senders have them whichever language the receiver is written in.
    conditions = _swift_ipc_file_conditions(receiver)
    message_types = []
    for message in receiver.messages:
        if message.is_async_reply:
            continue
        # A message is declared once, so a condition Swift evaluates differently can only keep or drop it, never change its arguments.
        condition = _swift_ipc_condition(receiver, message.condition, message) if message.condition else None
        message_types.append(surround_in_condition(_swift_ipc_message_type(receiver, message, numbers), condition, '    '))
    return _swift_ipc_file(conditions, ['enum %sMessages {\n' % receiver.name, '\n'.join(message_types), '}\n'])


def _swift_ipc_enabled_by_guard(indentation, enabled_by, enabled_by_conjunction):
    operator = enabled_by_conjunction or '&&'
    features = ['message.isEnabled(.%s)' % swift_types.swift_ipc_name(shared_preference_name(preference)) for preference in enabled_by]
    condition = (' %s ' % operator).join(features)
    body = 'return message.disabledMessage()'
    # swift-format writes the first layout that fits of these two, and leaves the third, one operand per line, as it is.
    for lines in (['%sguard %s else { %s }' % (indentation, condition, body)],
                  ['%sguard %s else {' % (indentation, condition), '%s    %s' % (indentation, body), '%s}' % indentation]):
        if all(len(line) <= swift_types.SWIFT_LINE_LENGTH for line in lines):
            break
    else:
        lines = ['%sguard' % indentation, '%s    %s' % (indentation, features[0])]
        lines += ['%s        %s %s' % (indentation, operator, feature) for feature in features[1:]]
        lines.append('%selse { %s }' % (indentation, body))
    return ''.join('%s\n' % line for line in lines)


def _swift_ipc_handler_signature(receiver, message):
    parameters = ', '.join(['_: %s' % swift_type for _, swift_type, _ in _swift_ipc_arguments(message.parameters)])
    effects = '[throws(IPCHandlerError)]' if _swift_ipc_handler_cannot_suspend(receiver, message) else '[async] [throws(IPCHandlerError)]'
    replies = _swift_ipc_arguments(message.reply_parameters or [])
    reply = ' -> %s' % _swift_ipc_reply_type(replies) if replies else ''
    return 'func %s(%s) %s%s' % (swift_types.swift_ipc_name(handler_function_name(message)), parameters, effects, reply)


def generate_swift_ipc_dispatch(receiver, receiver_numbers):
    """<Receiver>MessageDispatch.swift: how a Swift receiver hands each message to its handler.

    receiver_numbers is get_receiver_numbers() of the global model."""
    assert receiver.is_swift_ipc_receiver()
    receiver.enforce_swift_ipc_argument_types()
    receiver.enforce_swift_ipc_dispatch_attributes()
    if receiver.name not in receiver_numbers:
        raise Exception('ERROR: %s: there is no number for ReceiverName::%s: number the receivers of the global model, from model.generate_global_model()' % (receiver.name, receiver.name))
    conditions = _swift_ipc_file_conditions(receiver, receiver.swift_ipc_enabled_by)

    result = []
    result.append('extension %s {\n' % receiver.name)
    result.append('    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: %d) }\n' % receiver_numbers[receiver.name])
    result.append('\n')
    result.append('    func didReceive(_ message: inout IPCIncomingMessage<Transport>) {\n')
    if receiver.receiver_enabled_by:
        result.append(_swift_ipc_enabled_by_guard('        ', receiver.receiver_enabled_by, receiver.receiver_enabled_by_conjunction))
    result.append('        switch message.name {\n')
    for message in receiver.messages:
        if message.is_async_reply:
            continue
        _enforce_swift_ipc_message_constraints(receiver, message)
        message_type = '%sMessages.%s' % (receiver.name, swift_types.swift_ipc_name(message.name))
        case = []
        case.append('        // %s\n' % _swift_ipc_handler_signature(receiver, message))
        case.append('        case %s.name:\n' % message_type)
        if message.enabled_by:
            case.append(_swift_ipc_enabled_by_guard('            ', message.enabled_by, message.enabled_by_conjunction))
        handle = 'handle' if message.reply_parameters is None else 'handleWithReply'
        # Through self, so that only a member of the receiver can be the handler; its signature chooses the bind and handle overloads.
        handler = 'self.%s' % swift_types.swift_ipc_name(handler_function_name(message))
        bound = swift_types.swift_wrapped_list(' ' * 16, '%s.bind' % message_type, [handler, 'to: message.connection'])
        case.append(_swift_ipc_list('            ', 'message.%s' % handle, ['%s.self' % message_type, '\n'.join(bound).lstrip()]))
        # A message is declared once, so a condition Swift evaluates differently can only keep or drop it, never change its arguments.
        condition = _swift_ipc_condition(receiver, message.condition, message) if message.condition else None
        result.append(surround_in_condition(''.join(case), condition, '        '))
    result.append('        default:\n')
    result.append('            message.unknownMessage()\n')
    result.append('        }\n')
    result.append('    }\n')
    result.append('}\n')
    return _swift_ipc_file(conditions, result)


def _swift_ipc_feature_condition(uses):
    # A use that needs everything another use needs, and more, adds nothing to the disjunction.
    uses = [use for use in uses if not any(set(other) < set(use) for other in uses)]
    conjunctions = [' && '.join('(%s)' % term if '||' in term else term for term in use) for use in sorted(uses, key=lambda use: (len(use), use))]
    if len(conjunctions) == 1:
        return conjunctions[0]
    return ' || '.join(parser.bracket_if_needed(conjunction) for conjunction in conjunctions)


def get_swift_ipc_features(receivers):
    """(name, C++ condition) for each preference that the dispatch of a Swift receiver checks, in IPCFeature order.

    The condition is where the C++ dispatch would name the preference, because some members of
    SharedPreferencesForWebProcess exist only under an #if."""
    uses = collections.defaultdict(dict)
    for receiver in receivers:
        if not receiver.is_swift_ipc_receiver():
            continue
        receiver_terms = ['ENABLE(%s)' % receiver.swift_ipc_enabled_by] + ([receiver.condition] if receiver.condition else [])
        gates = [(receiver.receiver_enabled_by, receiver_terms)]
        gates += [(message.enabled_by, receiver_terms + ([message.condition] if message.condition else [])) for message in receiver.messages if not message.is_async_reply]
        for enabled_by, terms in gates:
            for preference in enabled_by or []:
                uses[shared_preference_name(preference)].setdefault(frozenset(terms), tuple(dict.fromkeys(terms)))
    return [(name, _swift_ipc_feature_condition(list(uses[name].values()))) for name in sorted(uses)]


def generate_swift_ipc_features(receivers):
    """SwiftIPCFeatures.swift: the IPCFeature that a Swift receiver's dispatch names each preference with."""
    body = ['extension IPCFeature {\n']
    for index, (name, _) in enumerate(get_swift_ipc_features(receivers)):
        body.append('    static var %s: IPCFeature { IPCFeature(index: %d) }\n' % (swift_types.swift_ipc_name(name), index))
    body.append('}\n')
    return _swift_ipc_file(swift_types.SWIFT_IPC_FILE_CONDITIONS, body)


def generate_swift_ipc_features_header(receivers):
    """SwiftIPCFeatures.h: how the Swift IPC runtime reads the preference that an IPCFeature names."""
    result = []
    result.append(_license_header)
    result.append('\n')
    result.append('#pragma once\n')
    result.append('\n')
    result.append('#if ENABLE(SWIFT_IPC)\n')
    result.append('\n')
    result.append('namespace WebKit {\n')
    result.append('struct SharedPreferencesForWebProcess;\n')
    result.append('}\n')
    result.append('\n')
    result.append('namespace IPC {\n')
    result.append('\n')
    result.append("// Whether a preference that gates a Swift receiver's messages is on. The numbers are those of IPCFeature in SwiftIPCFeatures.swift.\n")
    result.append('bool swiftIPCIsFeatureEnabled(const WebKit::SharedPreferencesForWebProcess&, uint16_t feature);\n')
    result.append('\n')
    result.append('}\n')
    result.append('\n')
    result.append('#endif // ENABLE(SWIFT_IPC)\n')
    return ''.join(result)


def generate_swift_ipc_features_implementation(receivers):
    """SwiftIPCFeatures.cpp: the IPCFeature numbers of generate_swift_ipc_features(), mapped to SharedPreferencesForWebProcess."""
    features = get_swift_ipc_features(receivers)
    result = []
    result.append(_license_header)
    result.append('\n')
    result.append('#include "config.h"\n')
    result.append('#include "SwiftIPCFeatures.h"\n')
    result.append('\n')
    result.append('#if ENABLE(SWIFT_IPC)\n')
    result.append('\n')
    result.append('#include "SharedPreferencesForWebProcess.h"\n')
    result.append('\n')
    result.append('namespace IPC {\n')
    result.append('\n')
    result.append('bool swiftIPCIsFeatureEnabled(const WebKit::SharedPreferencesForWebProcess& preferences, uint16_t feature)\n')
    result.append('{\n')
    if features:
        result.append('    switch (feature) {\n')
        for condition, numbered_features in itertools.groupby(enumerate(features), lambda numbered_feature: numbered_feature[1][1]):
            result.append('#if %s\n' % condition)
            for index, (name, _) in numbered_features:
                result.append('    case %d:\n' % index)
                result.append('        return preferences.%s;\n' % name)
            result.append('#endif\n')
        result.append('    }\n')
    # Every case can be compiled out.
    result.append('    UNUSED_PARAM(preferences);\n')
    if not features:
        result.append('    UNUSED_PARAM(feature);\n')
    result.append('    return false;\n')
    result.append('}\n')
    result.append('\n')
    result.append('}\n')
    result.append('\n')
    result.append('#endif // ENABLE(SWIFT_IPC)\n')
    return ''.join(result)


def generate_message_names_header(receivers):
    result = []
    result.append(_license_header)
    result.append('\n')
    result.append('#pragma once\n')
    result.append('\n')
    result.append('#include "WebKitSharedExportMacros.h"\n')
    result.append('#include <algorithm>\n')
    result.append('#include <array>\n')
    result.append('#include <atomic>\n')
    result.append('#include <span>\n')
    result.append('#include <type_traits>\n')
    result.append('#include <wtf/EnumTraits.h>\n')
    result.append('#include <wtf/text/ASCIILiteral.h>\n')
    result.append('\n')
    result.append('namespace IPC {\n')
    result.append('\n')
    result.append('enum class ProcessName : uint8_t {\n')
    for name in PROCESS_NAMES:
        result.append('    %s,\n' % name)
    result.append('    Unknown\n')
    result.append('};\n')
    result.append('\n')
    result.append('enum class ReceiverName : uint8_t {')
    result.append('\n    ')
    enums = ['%s = %d' % item for item in get_receiver_numbers(receivers).items()]
    result.append('\n    , '.join(enums))
    result.append('\n    , Invalid = %d' % (len(enums) + 1))
    result.append('\n};\n')
    result.append('\n')

    result.append('enum class MessageName : uint16_t {\n')
    message_enumerators = get_message_enumerators(receivers)
    numbers = get_message_numbers(receivers)
    has_any_async_reply = any(e.has_async_reply() for e in message_enumerators)
    seen_synchronous = False
    seen_async_reply = False
    for (condition, synchronous, has_async_reply), enumerators in itertools.groupby(message_enumerators, lambda e: (e.condition(), e.synchronous(), e.has_async_reply())):
        enumerators = list(enumerators)
        if not synchronous and has_async_reply and not seen_async_reply:
            result.append('    FirstAsyncWithReply = %d,\n' % numbers[str(enumerators[0])])
            result.append('    LastAsyncWithoutReply = FirstAsyncWithReply - 1,\n')
            seen_async_reply = True
        if synchronous and not seen_synchronous:
            result.append('    FirstSynchronous = %d,\n' % numbers[str(enumerators[0])])
            result.append('    LastAsynchronous = FirstSynchronous - 1,\n')
            seen_synchronous = True
        if condition:
            result.append('#if %s\n' % condition)
        for enumerator in enumerators:
            result.append('    %s = %d,\n' % (enumerator, numbers[str(enumerator)]))
        if condition:
            result.append('#endif\n')
    result.append('    Count = %d,\n' % len(numbers))
    result.append('    Invalid = Count,\n')
    result.append('    Last = Count - 1\n')
    result.append('};\n')
    result.append('\n')
    result.append('namespace Detail {\n')
    result.append('struct MessageDescription {\n')
    result.append('    const char* description;\n')
    result.append('    MessageName name;\n')
    result.append('    ReceiverName receiverName;\n')
    for fname, _ in sorted(attributes_to_generate_validators.items()):
        result.append('    bool %s : 1;\n' % fname)
    result.append('    bool isAsyncReply : 1;\n')
    result.append('    ProcessName dispatchedFrom;\n')
    result.append('    ProcessName dispatchedTo;\n')
    result.append('};\n')
    result.append('}\n')
    result.append('\n')
    result.append('// The messages that a process sends or receives, ending with the entry for MessageName::Invalid.\n')
    result.append('struct MessageTable {\n')
    result.append('    std::span<const Detail::MessageDescription> descriptions;\n')
    result.append('    // The entry in descriptions for each MessageName. The complete table has none: its entries are in MessageName order.\n')
    result.append('    std::span<const uint16_t> indices;\n')
    result.append('};\n')
    result.append('\n')
    result.append('const MessageTable& completeMessageTable();\n')
    for process in PER_PROCESS_MESSAGE_TABLES:
        if process_message_table_condition(process):
            result.append('#if %s\n' % process_message_table_condition(process))
        result.append('const MessageTable& %s();\n' % process_message_table_function(process))
        if process_message_table_condition(process):
            result.append('#endif\n')
    result.append('\n')
    result.append('// Installs the table this process looks messages up in. A lookup before the first install crashes.\n')
    result.append('WEBKIT_SHARED_EXPORT void setMessageTable(const MessageTable&);\n')
    result.append('\n')
    result.append('namespace Detail {\n')
    result.append('WEBKIT_SHARED_EXPORT extern std::atomic<const MessageTable*> installedMessageTable;\n')
    result.append('[[noreturn]] WEBKIT_SHARED_EXPORT void messageTableNotInstalled();\n')
    result.append('\n')
    result.append('inline const MessageDescription& messageDescription(MessageName messageName)\n')
    result.append('{\n')
    result.append('    auto* table = installedMessageTable.load(std::memory_order_relaxed);\n')
    result.append('    if (!table) [[unlikely]]\n')
    result.append('        messageTableNotInstalled();\n')
    result.append('    auto index = static_cast<size_t>(std::min(messageName, MessageName::Last));\n')
    result.append('    return table->descriptions[table->indices.empty() ? index : table->indices[index]];\n')
    result.append('}\n')
    result.append('}\n')
    result.append('\n')
    fnames = [('ReceiverName', 'receiverName', '%s'), ('ASCIILiteral', 'description', 'ASCIILiteral::fromLiteralUnsafe(%s)')]
    fnames += [('bool', fname, '%s') for fname, _ in sorted(attributes_to_generate_validators.items())]
    fnames += [('bool', 'messageIsReplyToAsyncWithReply', '%s')]
    for returnType, fname, wrapper in fnames:
        field = 'isAsyncReply' if fname == 'messageIsReplyToAsyncWithReply' else fname
        result.append('inline %s %s(MessageName messageName)\n' % (returnType, fname))
        result.append('{\n')
        result.append('    return %s;\n' % (wrapper % ('Detail::messageDescription(messageName).%s' % field)))
        result.append('}\n')
        result.append('\n')
    result.append('constexpr bool messageIsSync(MessageName name)\n')
    result.append('{\n')
    if seen_synchronous:
        result.append('    return name >= MessageName::FirstSynchronous;\n')
    else:
        result.append('    UNUSED_PARAM(name);\n')
        result.append('    return false;\n')
    result.append('}\n')
    result.append('\n')
    result.append('constexpr bool messageIsAsyncWithReply(MessageName name)\n')
    result.append('{\n')
    if not has_any_async_reply:
        result.append('    UNUSED_PARAM(name);\n')
        result.append('    return false;\n')
    elif seen_synchronous:
        result.append('    return name >= MessageName::FirstAsyncWithReply && name < MessageName::FirstSynchronous;\n')
    else:
        result.append('    return name >= MessageName::FirstAsyncWithReply && name <= MessageName::Last;\n')
    result.append('}\n')
    result.append('\n')
    result.append('ASCIILiteral processLiteral(ProcessName);\n')
    result.append('ASCIILiteral dispatchedFrom(MessageName);\n')
    result.append('ASCIILiteral dispatchedTo(MessageName);\n')
    result.append('\n')
    result.append('} // namespace IPC\n')
    result.append('\n')
    result.append('namespace WTF {\n')
    result.append('\n')
    result.append('template<> constexpr bool isValidEnum<IPC::MessageName>(std::underlying_type_t<IPC::MessageName> messageName)\n')
    result.append('{\n')
    result.append('    return messageName <= std::to_underlying(IPC::MessageName::Last);\n')
    result.append('}\n')
    result.append('\n')
    result.append('} // namespace WTF\n')
    return ''.join(result)


def message_is_in_process_table(enumerator, process):
    """Whether the process sends or receives the message (or its reply), or its sender or receiver isn't declared."""
    def processes(dispatched_x):
        return set(dispatched_x.split('|')) if dispatched_x else None
    dispatched_from = processes(enumerator.receiver.receiver_dispatched_from)
    dispatched_to = processes(enumerator.receiver.receiver_dispatched_to)
    if dispatched_from is None or dispatched_to is None:
        return True
    return process in dispatched_from or process in dispatched_to


def message_description_initializer(enumerator):
    result = ['    Detail::MessageDescription { "%s", MessageName::%s, ReceiverName::%s' % (enumerator, enumerator, enumerator.receiver.name)]
    for attr_list in sorted(attributes_to_generate_validators.values()):
        value = "true" if (set(attr_list).intersection(set(enumerator.messages[0].attributes).union(set(enumerator.receiver.attributes))) and not enumerator.messages[0].is_async_reply) else "false"
        result.append(', %s' % value)
    result.append(', %s' % ("true" if enumerator.messages[0].is_async_reply else "false"))
    if enumerator.messages[0].is_async_reply:
        result.append(', ProcessName::%s' % process_name_enumerator(enumerator.receiver.receiver_dispatched_to))
        result.append(', ProcessName::%s' % process_name_enumerator(enumerator.receiver.receiver_dispatched_from))
    else:
        result.append(', ProcessName::%s' % process_name_enumerator(enumerator.receiver.receiver_dispatched_from))
        result.append(', ProcessName::%s' % process_name_enumerator(enumerator.receiver.receiver_dispatched_to))
    result.append(' },\n')
    return ''.join(result)


def invalid_message_description_initializer():
    return '    Detail::MessageDescription { "<invalid message name>", MessageName::Invalid, ReceiverName::Invalid%s, false, ProcessName::Unknown, ProcessName::Unknown }\n' % (", false" * len(attributes_to_generate_validators))


def generate_message_descriptions(result, enumerators, fill_compiled_out=False):
    for condition, grouped in itertools.groupby(enumerators, lambda e: e.condition()):
        grouped = list(grouped)
        if condition:
            result.append('#if %s\n' % condition)
        for enumerator in grouped:
            result.append(message_description_initializer(enumerator))
        if condition and fill_compiled_out:
            result.append('#else\n')
            result.append((invalid_message_description_initializer().rstrip('\n') + ',\n') * len(grouped))
        if condition:
            result.append('#endif\n')
    result.append(invalid_message_description_initializer())


def generate_message_names_implementation(receivers):
    result = []
    result.append(_license_header)
    result.append('\n')
    result.append('#include "config.h"\n')
    result.append('#include "MessageNames.h"\n')
    result.append('\n')
    result.append('namespace IPC {\n')
    result.append('\n')
    result.append('static constexpr std::array<Detail::MessageDescription, static_cast<size_t>(MessageName::Count) + 1> completeMessageDescriptions {\n')
    generate_message_descriptions(result, get_message_enumerators(receivers), fill_compiled_out=True)
    result.append('};\n')
    result.append('\n')
    result.append('// A message that this build compiles out keeps its place, with an entry like the one for MessageName::Invalid.\n')
    result.append('static_assert([] {\n')
    result.append('    for (size_t i = 0; i < completeMessageDescriptions.size(); ++i) {\n')
    result.append('        auto& description = completeMessageDescriptions[i];\n')
    result.append('        if (description.name == MessageName::Invalid) {\n')
    result.append('            if (description.receiverName != ReceiverName::Invalid)\n')
    result.append('                return false;\n')
    result.append('        } else if (static_cast<size_t>(description.name) != i)\n')
    result.append('            return false;\n')
    result.append('    }\n')
    result.append('    return completeMessageDescriptions.back().name == MessageName::Invalid;\n')
    result.append('}());\n')
    result.append('\n')
    result.append('static constexpr MessageTable completeTable { std::span { completeMessageDescriptions }, { } };\n')
    result.append('\n')
    result.append('const MessageTable& completeMessageTable()\n')
    result.append('{\n')
    result.append('    return completeTable;\n')
    result.append('}\n')
    result.append('\n')
    result.append('} // namespace IPC\n')
    return ''.join(result)


def generate_process_message_table_implementation(receivers, process):
    condition = process_message_table_condition(process)
    result = []
    result.append(_license_header)
    result.append('\n')
    result.append('#include "config.h"\n')
    result.append('#include "MessageNames.h"\n')
    result.append('\n')
    if condition:
        result.append('#if %s\n' % condition)
        result.append('\n')
    result.append('#include <limits>\n')
    result.append('\n')
    result.append('namespace IPC {\n')
    result.append('\n')
    result.append('// The messages that the %s process sends or receives, and the ones whose sender or receiver is not declared.\n' % process)
    prefix = process_message_table_function(process)[:-len('MessageTable')]
    result.append('static constexpr Detail::MessageDescription %sMessageDescriptions[] {\n' % prefix)
    generate_message_descriptions(result, [e for e in get_message_enumerators(receivers) if message_is_in_process_table(e, process)])
    result.append('};\n')
    result.append('\n')
    result.append('static_assert(std::size(%sMessageDescriptions) <= std::numeric_limits<uint16_t>::max());\n' % prefix)
    result.append('\n')
    result.append('// Messages that are not in the table get the last entry, for MessageName::Invalid.\n')
    result.append('static constexpr auto %sMessageIndices = [] {\n' % prefix)
    result.append('    std::array<uint16_t, static_cast<size_t>(MessageName::Count) + 1> indices { };\n')
    result.append('    indices.fill(static_cast<uint16_t>(std::size(%sMessageDescriptions) - 1));\n' % prefix)
    result.append('    uint16_t entry = 0;\n')
    result.append('    for (auto& description : %sMessageDescriptions)\n' % prefix)
    result.append('        indices[static_cast<size_t>(description.name)] = entry++;\n')
    result.append('    return indices;\n')
    result.append('}();\n')
    result.append('\n')
    result.append('static constexpr MessageTable %sTable { std::span { %sMessageDescriptions }, std::span { %sMessageIndices } };\n' % (prefix, prefix, prefix))
    result.append('\n')
    result.append('const MessageTable& %s()\n' % process_message_table_function(process))
    result.append('{\n')
    result.append('    return %sTable;\n' % prefix)
    result.append('}\n')
    result.append('\n')
    result.append('} // namespace IPC\n')
    if condition:
        result.append('\n')
        result.append('#endif // %s\n' % condition)
    return ''.join(result)


def generate_message_names_lookup_implementation(receivers):
    result = []
    result.append(_license_header)
    result.append('\n')
    result.append('#include "config.h"\n')
    result.append('#include "MessageNames.h"\n')
    result.append('\n')
    result.append('namespace IPC {\n')
    result.append('\n')
    result.append('namespace Detail {\n')
    result.append('\n')
    result.append('std::atomic<const MessageTable*> installedMessageTable;\n')
    result.append('\n')
    result.append('NEVER_INLINE void messageTableNotInstalled()\n')
    result.append('{\n')
    result.append('    RELEASE_ASSERT_NOT_REACHED_WITH_MESSAGE("No IPC message table is installed: call IPC::setMessageTable() before the first lookup");\n')
    result.append('}\n')
    result.append('\n')
    result.append('} // namespace Detail\n')
    result.append('\n')
    result.append('void setMessageTable(const MessageTable& table)\n')
    result.append('{\n')
    result.append('    Detail::installedMessageTable.store(&table, std::memory_order_relaxed);\n')
    result.append('}\n')
    result.append('\n')
    result.append('ASCIILiteral processLiteral(ProcessName name)\n')
    result.append('{\n')
    result.append('    switch (name) {\n')
    for name in PROCESS_NAMES:
        result.append('    case ProcessName::%s:\n' % name)
        result.append('        return "%s";\n' % name)
    result.append('    case ProcessName::Unknown:\n')
    result.append('        return "Unknown";\n')
    result.append('    default:\n')
    result.append('        RELEASE_ASSERT_NOT_REACHED();\n')
    result.append('    }\n')
    result.append('};\n')
    result.append('\n')
    result.append('ASCIILiteral dispatchedFrom(MessageName name)\n')
    result.append('{\n')
    result.append('    return processLiteral(Detail::messageDescription(name).dispatchedFrom);\n')
    result.append('};\n')
    result.append('\n')
    result.append('ASCIILiteral dispatchedTo(MessageName name)\n')
    result.append('{\n')
    result.append('    return processLiteral(Detail::messageDescription(name).dispatchedTo);\n')
    result.append('};\n')
    result.append('\n')
    result.append('} // namespace IPC\n')
    return ''.join(result)


def generate_js_value_conversion_function(result, receivers, function_name, decoder_function_name, argument_type, predicate=lambda message: True):
    result.append('std::optional<JSC::JSValue> %s(JSC::JSGlobalObject* globalObject, MessageName name, Decoder& decoder)' % function_name)
    result.append('{')
    result.append('    switch (name) {')
    for receiver in receivers:
        if receiver.has_attribute(BUILTIN_ATTRIBUTE):
            continue
        if receiver.condition:
            result.append('#if %s' % receiver.condition)
        previous_message_condition = None
        for message in receiver.messages:
            if not predicate(message):
                continue
            if previous_message_condition != message.condition:
                if previous_message_condition:
                    result.append('#endif')
                if message.condition:
                    result.append('#if %s' % message.condition)
            previous_message_condition = message.condition
            result.append('    case MessageName::%s_%s:' % (receiver.name, message.name))
            result.append('        return %s<MessageName::%s_%s>(globalObject, decoder);' % (decoder_function_name, receiver.name, message.name))
        if previous_message_condition:
            result.append('#endif')
        if receiver.condition:
            result.append('#endif')
    result.append('    default:')
    result.append('        break;')
    result.append('    }')
    result.append('    return std::nullopt;')
    result.append('}')


def generate_js_argument_descriptions(receivers, function_name, arguments_from_message):
    result = []
    result.append('std::optional<Vector<ArgumentDescription>> %s(MessageName name)' % function_name)
    result.append('{')
    result.append('    switch (name) {')
    for receiver in receivers:
        if receiver.has_attribute(BUILTIN_ATTRIBUTE):
            continue
        if receiver.condition:
            result.append('#if %s' % receiver.condition)
        previous_message_condition = None
        for message in receiver.messages:
            if message.has_attribute(BUILTIN_ATTRIBUTE):
                continue
            argument_list = arguments_from_message(message)
            if argument_list is None:
                continue
            if previous_message_condition != message.condition:
                if previous_message_condition:
                    result.append('#endif')
                if message.condition:
                    result.append('#if %s' % message.condition)
            previous_message_condition = message.condition
            result.append('    case MessageName::%s_%s:' % (receiver.name, message.name))

            if not len(argument_list):
                result.append('        return Vector<ArgumentDescription> { };')
                continue

            result.append('        return Vector<ArgumentDescription> {')
            for argument in argument_list:
                result.append('            { "%s"_s, "%s"_s },' % (argument.name, argument.type))
            result.append('        };')
        if previous_message_condition:
            result.append('#endif')
        if receiver.condition:
            result.append('#endif')
    result.append('    default:')
    result.append('        break;')
    result.append('    }')
    result.append('    return std::nullopt;')
    result.append('}')
    return result


def header_and_condition_from_parameter(parameter, message, receiver):
    type = parameter.type
    if type.startswith('std::optional<') and type.endswith('>'):
        type = type[14: len(type) - 1]
    headers = []
    for header in headers_for_type(type, True):
        conditions = []
        if message.condition is not None:
            conditions.append(message.condition)
        if receiver.condition is not None:
            conditions.append(receiver.condition)
        headers.append((header, ' && '.join(conditions)))
    return headers


def generate_message_argument_description_implementation(receivers, receiver_headers):
    result = []
    result.append(_license_header)
    result.append('#include "config.h"')
    result.append('#include "MessageArgumentDescriptions.h"')
    result.append('')
    result.append('#include "MessageNames.h"')
    result.append('')
    result.append('#if ENABLE(IPC_TESTING_API) || !LOG_DISABLED')
    result.append('')
    result.append('namespace IPC {')
    result.append('')

    result += generate_js_argument_descriptions(receivers, 'messageArgumentDescriptions', lambda message: message.parameters)

    result.append('')

    result += generate_js_argument_descriptions(receivers, 'messageReplyArgumentDescriptions', lambda message: message.reply_parameters)

    result.append('')

    result.append('} // namespace WebKit')
    result.append('')
    result.append('#endif // ENABLE(IPC_TESTING_API) || !LOG_DISABLED')
    result.append('')
    return '\n'.join(result)


# Separate from the argument descriptions, which IPC logging needs without every process's message receivers.
def generate_message_argument_js_value_implementation(receivers):
    result = []
    result.append(_license_header)
    result.append('#include "config.h"')
    result.append('')
    result.append('#include "JSIPCBinding.h"')
    result.append('#include "MessageArgumentDescriptions.h"')
    result.append('#include "MessageNames.h"')
    result.append('')
    result.append('#if ENABLE(IPC_TESTING_API)')
    result.append('')
    result.append('namespace IPC {')
    result.append('')

    generate_js_value_conversion_function(result, receivers, 'jsValueForArguments', 'jsValueForDecodedMessage', 'Arguments')

    result.append('')

    generate_js_value_conversion_function(result, receivers, 'jsValueForReplyArguments', 'jsValueForDecodedMessageReply', 'ReplyArguments', lambda message: message.reply_parameters is not None)

    result.append('')
    result.append('Vector<ASCIILiteral> serializedIdentifiers()')
    result.append('{')
    result.append('    return {')

    for identifier in serialized_identifiers():
        result.append('        "' + identifier + '"_s,')

    result.append('    };')
    result.append('}')

    result.append('')
    result.append('} // namespace IPC')
    result.append('')
    result.append('#endif // ENABLE(IPC_TESTING_API)')
    result.append('')
    return '\n'.join(result)
