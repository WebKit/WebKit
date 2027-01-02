# Copyright (C) 2010-2023 Apple Inc. All rights reserved.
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

# Examples of how to run:
# python3 Source/WebKit/Scripts/webkit/messages_unittest.py [-r]
# cd Source/WebKit/Scripts && python3 -m webkit.messages_unittest
# cd Source/WebKit/Scripts && python3 -m unittest discover -p '*_unittest.py'

from __future__ import print_function
import copy
import os
import re
import sys
import unittest

from io import StringIO

module_directory = os.path.dirname(os.path.abspath(__file__))

sys.path.append(os.path.abspath(os.path.join(module_directory, os.path.pardir)))
from webkit import messages, model, parser  # noqa: E402

tests_directory = os.path.join(module_directory, 'tests')

reset_results = False

_test_receiver_names = [
    'TestWithCVPixelBuffer',
    'TestWithDeferSendingOption',
    'TestWithDispatchedFromAndTo',
    'TestWithEnabledBy',
    'TestWithEnabledByAndConjunction',
    'TestWithEnabledByOrConjunction',
    'TestWithIfMessage',
    'TestWithImageData',
    'TestWithLegacyReceiver',
    'TestWithMultiLineExtendedAttributes',
    'TestWithMultipleDispatchedFrom',
    'TestWithoutAttributes',
    'TestWithoutUsingIPCConnection',
    'TestWithSemaphore',
    'TestWithSpanOfConst',
    'TestWithStream',
    'TestWithStreamBatched',
    'TestWithStreamBuffer',
    'TestWithStreamServerConnectionHandle',
    'TestWithStreamSwift',
    'TestWithStreamSwiftEnabledBy',
    'TestWithStringImpl',
    'TestWithSuperclass',
    'TestWithSuperclassAndWantsAsyncDispatch',
    'TestWithSuperclassAndWantsDispatch',
    'TestWithSwift',
    'TestWithSwiftConditionally',
    'TestWithSwiftConditionallyAndEnabledBy',
    'TestWithSwiftIPC',
    'TestWithSwiftIPCEnabledBy',
    'TestWithSwiftIPCMessagesOnly',
    'TestWithSwiftIPCStream',
    'TestWithSwiftTypes',
    'TestWithSwiftTypesOptIn',
    'TestWithValidator',
    'TestWithWantsAsyncDispatch',
    'TestWithWantsDispatch',
    'TestWithWantsDispatchNoSyncMessages',
]


def receiver_header_file_name(receiver_name):
    return '%sMessages.h' % receiver_name


def receiver_implementation_file_name(receiver_name):
    return '%sMessageReceiver.cpp' % receiver_name


def parse_receiver(receiver_name):
    with open(os.path.join(tests_directory, '{}.messages.in'.format(receiver_name))) as in_file:
        return parser.parse(in_file)
    assert(False)


class GeneratedFileContentsTest(unittest.TestCase):
    def setUp(self):
        self.test_receivers = [parse_receiver(receiver_name) for receiver_name in _test_receiver_names]
        self.receivers = model.generate_global_model(self.test_receivers)

    def assertGeneratedFileContentsEqual(self, actual_file_contents, expected_file_name):
        try:
            if reset_results:
                with open(os.path.join(tests_directory, expected_file_name), mode='w') as out_file:
                    out_file.write(actual_file_contents)
                return

            with open(os.path.join(tests_directory, expected_file_name), mode='r') as in_file:
                expected_file_contents = in_file.read()
            actual_line_list = actual_file_contents.splitlines(False)
            expected_line_list = expected_file_contents.splitlines(False)

            for index, actual_line in enumerate(actual_line_list):
                self.assertEqual(actual_line, expected_line_list[index])

            self.assertEqual(len(actual_line_list), len(expected_line_list))
        except Exception:
            sys.stderr.write('In expected file %s\n' % expected_file_name)
            raise

    def test_receiver(self):
        for receiver_name, receiver in zip(_test_receiver_names, self.test_receivers):
            header_contents = messages.generate_messages_header(receiver)
            self.assertGeneratedFileContentsEqual(header_contents, os.path.join(tests_directory, '{}Messages.h'.format(receiver_name)))
            implementation_contents = messages.generate_message_handler(receiver)
            self.assertGeneratedFileContentsEqual(implementation_contents, os.path.join(tests_directory, '{}MessageReceiver.cpp'.format(receiver_name)))
            if receiver.swift_receiver or receiver.swift_receiver_build_enabled_by:
                swift_implementation_contents = messages.generate_swift_message_handler(receiver)
                self.assertGeneratedFileContentsEqual(swift_implementation_contents, os.path.join(tests_directory, '{}MessageReceiver.swift'.format(receiver_name)))

    def test_swift_ipc_messages(self):
        numbers = messages.get_message_numbers(self.receivers)
        for receiver_name, receiver in zip(_test_receiver_names, self.test_receivers):
            if receiver.swift_ipc_messages:
                contents = messages.generate_swift_ipc_messages(receiver, numbers)
                self.assertGeneratedFileContentsEqual(contents, os.path.join(tests_directory, '{}Messages.swift'.format(receiver_name)))

    def test_swift_ipc_dispatch(self):
        receiver_numbers = messages.get_receiver_numbers(self.receivers)
        for receiver_name, receiver in zip(_test_receiver_names, self.test_receivers):
            if receiver.is_swift_ipc_receiver():
                contents = messages.generate_swift_ipc_dispatch(receiver, receiver_numbers)
                self.assertGeneratedFileContentsEqual(contents, os.path.join(tests_directory, '{}MessageDispatch.swift'.format(receiver_name)))
            else:
                self.assertFalse(os.path.exists(os.path.join(tests_directory, '{}MessageDispatch.swift'.format(receiver_name))))

    def test_swift_ipc_features(self):
        self.assertGeneratedFileContentsEqual(messages.generate_swift_ipc_features(self.receivers), os.path.join(tests_directory, 'SwiftIPCFeatures.swift'))
        self.assertGeneratedFileContentsEqual(messages.generate_swift_ipc_features_header(self.receivers), os.path.join(tests_directory, 'SwiftIPCFeatures.h'))
        self.assertGeneratedFileContentsEqual(messages.generate_swift_ipc_features_implementation(self.receivers), os.path.join(tests_directory, 'SwiftIPCFeatures.cpp'))
        features = [name for name, _ in messages.get_swift_ipc_features(self.receivers)]
        receiver_numbers = messages.get_receiver_numbers(self.receivers)
        checked = set()
        for receiver in self.test_receivers:
            if receiver.is_swift_ipc_receiver():
                checked.update(re.findall(r'message\.isEnabled\(\.(\w+)\)', messages.generate_swift_ipc_dispatch(receiver, receiver_numbers)))
        self.assertEqual(sorted(checked), features)

    def test_message_names(self):
        header_contents = messages.generate_message_names_header(self.receivers)
        self.assertGeneratedFileContentsEqual(header_contents, os.path.join(tests_directory, 'MessageNames.h'))
        implementation_contents = messages.generate_message_names_implementation(self.receivers)
        self.assertGeneratedFileContentsEqual(implementation_contents, os.path.join(tests_directory, 'MessageNames.cpp'))
        lookup_contents = messages.generate_message_names_lookup_implementation(self.receivers)
        self.assertGeneratedFileContentsEqual(lookup_contents, os.path.join(tests_directory, 'MessageNamesLookup.cpp'))
        for process in messages.PER_PROCESS_MESSAGE_TABLES:
            table_contents = messages.generate_process_message_table_implementation(self.receivers, process)
            self.assertGeneratedFileContentsEqual(table_contents, os.path.join(tests_directory, 'MessageNames{}.cpp'.format(process)))

    def test_message_names_without_async_with_reply_messages(self):
        receivers = model.generate_global_model([parse_receiver(receiver_name) for receiver_name in ['TestWithStreamBuffer', 'TestWithoutUsingIPCConnection']])
        header_contents = messages.generate_message_names_header(receivers)
        self.assertNotIn('FirstAsyncWithReply', header_contents)
        self.assertIn('constexpr bool messageIsAsyncWithReply(MessageName name)\n{\n    UNUSED_PARAM(name);\n    return false;\n}\n', header_contents)

    def test_message_argument_description(self):
        receiver_header_files = ['{}Messages.h'.format(receiver.name) for receiver in self.receivers]
        implementation_contents = messages.generate_message_argument_description_implementation(self.receivers, receiver_header_files)
        self.assertGeneratedFileContentsEqual(implementation_contents, os.path.join(tests_directory, 'MessageArgumentDescriptions.cpp'))

    def test_message_argument_js_value(self):
        implementation_contents = messages.generate_message_argument_js_value_implementation(self.receivers)
        self.assertGeneratedFileContentsEqual(implementation_contents, os.path.join(tests_directory, 'MessageArgumentJSValues.cpp'))


class MessageNumberTest(unittest.TestCase):
    def setUp(self):
        self.receivers = model.generate_global_model([parse_receiver(name) for name in _test_receiver_names])

    def test_every_message_has_an_explicit_number(self):
        numbers = messages.get_message_numbers(self.receivers)
        self.assertEqual(sorted(numbers.values()), list(range(len(numbers))))
        header = messages.generate_message_names_header(self.receivers)
        for name, number in numbers.items():
            self.assertIn('    %s = %d,\n' % (name, number), header)
        self.assertIn('    Count = %d,\n' % len(numbers), header)

    def test_numbers_do_not_depend_on_conditions(self):
        numbers = messages.get_message_numbers(self.receivers)
        receivers = copy.deepcopy(self.receivers)
        for receiver in receivers:
            receiver.condition = None
            for message in receiver.messages:
                message.condition = None
        self.assertEqual(numbers, messages.get_message_numbers(receivers))


class MessageReceiverImplementationTest(unittest.TestCase):
    def setUp(self):
        self.test_receivers = [parse_receiver(name) for name in _test_receiver_names]
        model.generate_global_model(self.test_receivers)

    def test_conditions_are_balanced(self):
        conditional_receiver = parse_swift_ipc_receiver(['Store(uint32_t value)', '[EnabledBy=LoadEnabled] Load() -> (bool loaded) Synchronous'], receiver_condition='ENABLE(TEST_CONDITION)')
        for receiver in self.test_receivers + [conditional_receiver]:
            lines = messages.generate_message_handler(receiver).splitlines()
            self.assertEqual(len([line for line in lines if line.startswith('#if')]), len([line for line in lines if line.startswith('#endif')]), receiver.name)

    def test_swift_receiver_keeps_the_testing_api(self):
        swift_receivers = [receiver for receiver in self.test_receivers if receiver.is_swift_ipc_receiver()]
        self.assertEqual(len(swift_receivers), 3)
        for receiver in swift_receivers:
            guard = '#if !ENABLE(%s)' % receiver.swift_ipc_enabled_by
            open_conditions = []
            guarded = []
            unguarded = []
            for line in messages.generate_message_handler(receiver).splitlines():
                (guarded if guard in open_conditions else unguarded).append(line)
                if line.startswith('#if'):
                    open_conditions.append(line)
                elif line.startswith('#endif'):
                    open_conditions.pop()
            self.assertIn('#include "%s.h"' % receiver.name, guarded)
            self.assertNotIn('#include "%s.h"' % receiver.name, unguarded)
            self.assertTrue(any('::didReceive' in line for line in guarded))
            self.assertFalse(any('::didReceive' in line for line in unguarded))
            for line in ('#include "%sMessages.h" // NOLINT' % receiver.name, '#include "JSIPCBinding.h"', '#if ENABLE(IPC_TESTING_API)'):
                self.assertIn(line, unguarded)
                self.assertNotIn(line, guarded)
            self.assertTrue(any('jsValueForDecodedMessage<' in line for line in unguarded))
            self.assertFalse(any('jsValueForDecodedMessage' in line for line in guarded))

    def test_swift_receiver_header_is_followed_by_a_blank_line(self):
        # check-webkit-style wants a blank line after the implementation file's own header, and accepts it before the #endif.
        for receiver in self.test_receivers:
            if receiver.is_swift_ipc_receiver():
                self.assertIn('\n#if !ENABLE(TEST_FEATURE)\n#include "%s.h"\n\n#endif // !ENABLE(TEST_FEATURE)\n#include "' % receiver.name, messages.generate_message_handler(receiver))

    def test_swift_receiver_flag_requires_swift_ipc(self):
        conditional_receiver = parse_swift_ipc_receiver(['Store(uint32_t value)'], extended_attributes='Swift=OTHER_FEATURE, ExceptionForEnabledBy', receiver_condition='ENABLE(TEST_CONDITION)')
        for receiver, flag in [(receiver, 'TEST_FEATURE') for receiver in self.test_receivers if receiver.is_swift_ipc_receiver()] + [(conditional_receiver, 'OTHER_FEATURE')]:
            self.assertIn('\n#include "config.h"\n#if ENABLE(%s) && !ENABLE(SWIFT_IPC)\n#error "ENABLE(%s) needs ENABLE(SWIFT_IPC)"\n#endif\n' % (flag, flag), messages.generate_message_handler(receiver))
        for receiver in self.test_receivers:
            if not receiver.is_swift_ipc_receiver():
                self.assertNotIn('#error', messages.generate_message_handler(receiver), receiver.name)


def parse_swift_ipc_receiver(messages_in, extended_attributes='Swift=TEST_FEATURE, ExceptionForEnabledBy', receiver_attributes='', receiver_condition=None, receiver_name='TestWithSwiftIPC'):
    contents = """
[%s, DispatchedFrom=WebContent, DispatchedTo=GPU]
messages -> %s %s{
    %s
}
""" % (extended_attributes, receiver_name, receiver_attributes + ' ' if receiver_attributes else '', '\n    '.join(messages_in))
    if receiver_condition:
        contents = '#if %s\n%s#endif\n' % (receiver_condition, contents)
    return parser.parse(StringIO(contents))


def generate_swift_ipc_messages(messages_in, **kwargs):
    receiver = parse_swift_ipc_receiver(messages_in, **kwargs)
    return messages.generate_swift_ipc_messages(receiver, messages.get_message_numbers(model.generate_global_model([receiver])))


def wrapped_swift_list(indentation, prefix, elements, suffix=''):
    """The layout swift-format gives a list that does not fit on one line."""
    return '%s%s(\n%s\n%s)%s\n' % (indentation, prefix, ',\n'.join('%s    %s' % (indentation, element) for element in elements), indentation, suffix)


def assertSwiftLinesFit(test, contents):
    for line in contents.splitlines():
        if not line.lstrip().startswith('//'):
            test.assertLessEqual(len(line), 140, line)


_ordinals = ('first', 'second', 'third', 'fourth', 'fifth')


class SwiftIPCMessagesTest(unittest.TestCase):
    def assertGenerationError(self, expected_error, messages_in, **kwargs):
        with self.assertRaises(Exception) as context:
            generate_swift_ipc_messages(messages_in, **kwargs)
        self.assertEqual(str(context.exception), expected_error)

    def test_keyword_names(self):
        contents = generate_swift_ipc_messages(['Store(uint32_t protocol, bool in, bool inout, String name) -> (String as, bool is)'])
        for line in [
            '        typealias Reply = (`as`: WTF.String, `is`: Bool)',
            '        var `protocol`: UInt32',
            '        var `in`: Bool',
            '        var `inout`: Bool',
            '        var name: WTF.String',
            '        init(`protocol`: UInt32, `in`: Bool, `inout`: Bool, name: WTF.String) {',
            '            self.`protocol` = `protocol`',
            '            let `in` = try IPCWire.Boolean.decode(from: &decoder)',
            '            self.init(protocol: `protocol`, in: `in`, `inout`: `inout`, name: name)',
            '            IPCWire.Boolean.encode(self.`inout`, to: &encoder)',
            '            IPCWire.WTFString.encode(reply.`as`, to: &encoder)',
            '            (as: try IPCWire.WTFString.decode(from: &decoder), is: try IPCWire.Boolean.decode(from: &decoder))',
        ]:
            self.assertIn(line + '\n', contents)

    def test_string_arguments(self):
        contents = generate_swift_ipc_messages(['Store(String text, Vector<String> texts) -> (std::optional<String> previous, Vector<std::optional<String>> others)'])
        for line in [
            '        typealias Reply = (previous: WTF.String?, others: [WTF.String?])',
            '        typealias Handler = (WTF.String, [WTF.String]) throws(IPCHandlerError) -> Reply',
            '        var text: WTF.String',
            '        var texts: [WTF.String]',
            '        init(text: WTF.String, texts: [WTF.String]) {',
            '            let text = try IPCWire.WTFString.decode(from: &decoder)',
            '            IPCWire.Vector<IPCWire.WTFString>.encode(self.texts, to: &encoder)',
            '            IPCWire.StdOptional<IPCWire.WTFString>.encode(reply.previous, to: &encoder)',
            '            IPCWire.Vector<IPCWire.StdOptional<IPCWire.WTFString>>.encode(reply.others, to: &encoder)',
        ]:
            self.assertIn(line + '\n', contents)

    def test_wtf_import(self):
        # Inside the conditions, so that a file whose code is compiled out needs no module.
        for messages_in in (['Store(String text)'], ['Load() -> (String text)'], ['Notify()', 'Load() -> (bool found, Vector<std::optional<String>> texts)'],
                            ['Notify()', '#if ENABLE(ONE)', 'Store(std::optional<String> text)', '#endif']):
            contents = generate_swift_ipc_messages(messages_in)
            self.assertIn('//\n\n#if compiler(>=6.5)\n#if ENABLE_SWIFT_IPC\n\nimport wtf\n\nenum TestWithSwiftIPCMessages {\n', contents)
            self.assertEqual(len(re.findall(r'^import\b', contents, re.MULTILINE)), 1)
        contents = generate_swift_ipc_messages(['Store(String text)'], receiver_condition='ENABLE(TEST_CONDITION)')
        self.assertIn('//\n\n#if compiler(>=6.5)\n#if ENABLE_SWIFT_IPC\n#if ENABLE_TEST_CONDITION\n\nimport wtf\n\nenum TestWithSwiftIPCMessages {\n', contents)
        for messages_in in (['Notify()'], ['Store(uint32_t value, WebKit::TestPoint point) -> (std::optional<uint64_t> key, Vector<bool> flags)']):
            contents = generate_swift_ipc_messages(messages_in)
            self.assertIn('//\n\n#if compiler(>=6.5)\n#if ENABLE_SWIFT_IPC\n\nenum TestWithSwiftIPCMessages {\n', contents)
            self.assertEqual(re.findall(r'^import\b', contents, re.MULTILINE), [])

    def test_keyword_message_name(self):
        self.assertIn('    struct `Any`: IPCMessageWithoutReply {\n', generate_swift_ipc_messages(['Any()']))

    def test_unmappable_message_condition(self):
        self.assertGenerationError("ERROR: TestWithSwiftIPC::Store: 'OS(DARWIN)' cannot be evaluated in Swift: OS() is not available there.",
                                   ['Load()', '#if OS(DARWIN)', 'Store(uint32_t value)', '#endif'])

    def test_unmappable_receiver_condition(self):
        self.assertGenerationError("ERROR: TestWithSwiftIPC: 'OS(DARWIN)' cannot be evaluated in Swift: OS() is not available there.",
                                   ['Store(uint32_t value)'], receiver_condition='OS(DARWIN)')

    def test_reserved_parameter_names(self):
        for name in ('decoder', 'self', 'IPCWire', 'IPCMessageName'):
            self.assertGenerationError("ERROR: TestWithSwiftIPC::Store: a Swift IPC message cannot have a parameter named '%s'" % name,
                                       ['Store(uint32_t value, bool %s)' % name])
        # Message types write these only where a type is expected, which a property or local does not hide.
        for name in ('IPCTypes', 'WTF', 'IPCConnection', 'Reply'):
            generate_swift_ipc_messages(['Store(String text, bool %s) -> (bool stored)' % name])

    def test_reserved_message_names(self):
        for name in ('Type', 'Protocol', 'Self', 'self', 'Message', 'message', 'WTF', 'Bool', 'UInt64', 'Void', 'Never', 'IPCWire', 'IPCTypes', 'IPCConnection', 'IPCMessageWithReply'):
            self.assertGenerationError("ERROR: TestWithSwiftIPC::%s: a Swift IPC message cannot be named '%s'" % (name, name), ['%s()' % name])
        # These compile: message types do not write them unqualified, or mean their own typealiases of the same name.
        for name in ('Reply', 'Handler', 'AsyncHandlerWithConnection', 'Connection', 'Transport', 'Optional', 'Array', 'IPCIncomingMessage', 'String'):
            generate_swift_ipc_messages(['%s()' % name])

    def test_message_named_string(self):
        # A string argument is WTF.String, which a message type named String does not hide.
        contents = generate_swift_ipc_messages(['String(String text) -> (Vector<String> texts)', 'Store(std::optional<String> text)'])
        code = [line.split('//')[0] for line in contents.splitlines()]
        self.assertEqual([line for line in code if re.search(r'(?<![\w.])String\b', line)], ['    struct String: IPCMessageWithReply {'])
        self.assertIn('        typealias Reply = [WTF.String]', code)
        self.assertIn('        var text: WTF.String?', code)
        self.assertIn(swift_handle_call('handleWithReply', 'String', 'string'), generate_swift_ipc_dispatch(['String(String text) -> (Vector<String> texts)']))

    def test_reserved_message_names_cover_what_message_types_write(self):
        contents = generate_swift_ipc_messages([
            'Store(bool a, uint8_t b, uint16_t c, uint32_t d, uint64_t e, int8_t f, int16_t g, int32_t h, int64_t i, size_t j, float k, double l, String m, '
            'Vector<std::optional<uint32_t>> n, WebKit::TestPoint o) -> (bool stored, String text)',
            'Notify()',
            'Flush() -> ()',
            'ReadInStream() -> (uint32_t value) Synchronous',
            'ReadOutOfStream() -> (uint32_t value) Synchronous NotStreamEncodableReply',
        ], receiver_attributes='Stream')
        declared = {'TestWithSwiftIPCMessages', 'Store', 'Notify', 'Flush', 'ReadInStream', 'ReadOutOfStream', 'Reply', 'Handler', 'HandlerWithConnection', 'AsyncHandler', 'AsyncHandlerWithConnection', 'Connection', 'Transport'}
        written = set()
        for line in contents.splitlines():
            if not line.lstrip().startswith(('//', '#')):
                written.update(re.findall(r'(?<![\w.`])[A-Z]\w*', line))
        self.assertIn('Never', written)
        self.assertIn('WTF', written)
        # With wtf imported, a bare String is WTF::String, so code that meant Swift's would have to write Swift.String.
        self.assertNotIn('String', written)
        self.assertLessEqual(written - declared, messages._SWIFT_IPC_RESERVED_MESSAGE_NAMES)

    def test_binding_a_handler_to_the_connection(self):
        contents = generate_swift_ipc_messages(['Notify()', 'Load(uint32_t key, String text) -> (bool found)'])
        self.assertIn('''
        static func bind<Transport>(_ handler: @escaping Handler, to _: IPCConnection<Transport>) -> Handler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping HandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> Handler {
            { try handler(connection, $0, $1) }
        }

        static func bind<Transport>(_ handler: @escaping AsyncHandler, to _: IPCConnection<Transport>) -> AsyncHandler {
            handler
        }

        static func bind<Transport>(
            _ handler: @escaping AsyncHandlerWithConnection<IPCConnection<Transport>>,
            to connection: IPCConnection<Transport>
        ) -> AsyncHandler {
            { try await handler(connection, $0, $1) }
        }
''', contents)
        self.assertIn('            { try handler(connection) }\n', contents)

    def test_binding_many_arguments(self):
        contents = generate_swift_ipc_messages(['Store(%s)' % ', '.join('bool flag%d' % index for index in range(30))])
        assertSwiftLinesFit(self, contents)
        arguments = ['connection'] + ['$%d' % index for index in range(30)]
        for function in ('try handler', 'try await handler'):
            self.assertIn('            {\n%s            }\n        }\n' % wrapped_swift_list(' ' * 16, function, arguments), contents)

    def test_every_binding_is_equally_generic(self):
        # Otherwise Swift would prefer one, and with it one of two plain methods, or two async ones, that have a handler's name.
        contents = generate_swift_ipc_messages(['Notify()', 'Load() -> (bool found)', 'InStream() -> (bool ok) Synchronous'], receiver_attributes='Stream')
        self.assertEqual(contents.count('func bind'), 4 + 4 + 2)
        self.assertEqual(contents.count('        static func bind<Transport>('), 4 + 4 + 2)
        self.assertNotIn('extension', generate_swift_ipc_dispatch(['Notify()']).split('extension TestWithSwiftIPC {')[1])

    def test_handlers_that_cannot_suspend_have_no_async_binding(self):
        in_stream, out_of_stream = [contents.split('    struct ')[1] for contents in (
            generate_swift_ipc_messages([message], receiver_attributes='Stream')
            for message in ('Read() -> (bool ok) Synchronous', 'Read() -> (bool ok) Synchronous NotStreamEncodableReply'))]
        self.assertIn('        ) -> Handler {\n', in_stream)
        self.assertNotIn('AsyncHandlerWithConnection', in_stream)
        self.assertNotIn('-> AsyncHandler {', in_stream)
        self.assertIn('        ) -> AsyncHandler {\n', out_of_stream)

    def test_synchronous_message_without_reply(self):
        self.assertGenerationError("ERROR: TestWithSwiftIPC::Flush: a Swift IPC message that is 'Synchronous' needs a reply", ['Flush() Synchronous'])

    def test_reply_stream_encodability(self):
        messages_in = ['InStream() -> (bool ok) Synchronous', 'OutOfStream() -> (bool ok) Synchronous NotStreamEncodableReply', 'Later() -> (bool ok)', 'Draw()']
        contents = generate_swift_ipc_messages(messages_in, receiver_attributes='Stream')
        self.assertEqual(contents.count('isReplyStreamEncodable'), 2)
        for name, value in (('InStream', 'true'), ('OutOfStream', 'false')):
            self.assertRegex(contents, r'    struct %s: IPCSynchronousMessage \{\n        static var name: IPCMessageName \{ IPCMessageName\(rawValue: \d+\) \}\n'
                                       r'        static var isReplyStreamEncodable: Bool \{ %s \}\n        typealias Reply = Bool\n' % (name, value))
        self.assertNotIn('isReplyStreamEncodable', generate_swift_ipc_messages(messages_in))

    def test_unmappable_argument_type(self):
        self.assertGenerationError("ERROR: TestWithSwiftIPC::Store: parameter 'url' of type 'URL' has no Swift form: Swift IPC messages cannot take 'URL'; "
                                   "they take only bool, fixed-width integers, size_t, float, double, String, Vector<T>, std::optional<T> and "
                                   "namespace-qualified types outside WTF and std that have a Swift form.", ['Store(URL url)'])

    def test_argument_type_with_an_underscore(self):
        self.assertGenerationError("ERROR: TestWithSwiftIPC::Store: parameter 'thing' of type 'WebKit::Inner_Thing' has no Swift form: Swift IPC does not support 'WebKit::Inner_Thing', "
                                   "because with an underscore in its qualified C++ name, its name in IPCWire.CxxName, WebKit_Inner_Thing, could also be another type's.", ['Store(WebKit::Inner_Thing thing)'])

    def test_missing_message_numbers(self):
        receiver = parse_swift_ipc_receiver(['Load(uint32_t key) -> (bool found)'])
        with self.assertRaises(Exception) as context:
            messages.generate_swift_ipc_messages(receiver, {})
        self.assertEqual(str(context.exception), "ERROR: TestWithSwiftIPC::Load: there is no number for MessageName::TestWithSwiftIPC_Load: "
                                                 "number the messages of the global model, from model.generate_global_model()")
        # Without the global model, a message has no enumerator for its reply.
        with self.assertRaises(Exception) as context:
            messages.generate_swift_ipc_messages(receiver, messages.get_message_numbers([receiver]))
        self.assertEqual(str(context.exception), "ERROR: TestWithSwiftIPC::Load: there is no number for MessageName::TestWithSwiftIPC_LoadReply: "
                                                 "number the messages of the global model, from model.generate_global_model()")

    def test_not_using_ipc_connection_has_reply_numbers(self):
        receiver = parse_swift_ipc_receiver(['Load(uint32_t key) -> (bool found)'], extended_attributes='SwiftMessages, ExceptionForEnabledBy', receiver_attributes='NotUsingIPCConnection')
        numbers = messages.get_message_numbers(model.generate_global_model([receiver]))
        contents = messages.generate_swift_ipc_messages(receiver, numbers)
        self.assertIn('        static var replyName: IPCMessageName { IPCMessageName(rawValue: %d) }\n' % numbers['TestWithSwiftIPC_LoadReply'], contents)

    def test_long_lists(self):
        arguments = ['%sPointWithALongName' % ordinal for ordinal in _ordinals]
        replies = ['%sReplyWithALongName' % ordinal for ordinal in _ordinals[:3]]
        contents = generate_swift_ipc_messages([
            'Store(%s) -> (%s)' % (', '.join('std::optional<WebKit::TestPoint> %s' % name for name in arguments), ', '.join('std::optional<WebKit::TestPoint> %s' % name for name in replies)),
            'Load(uint32_t key) -> (bool found, bool cached)',
        ])
        assertSwiftLinesFit(self, contents)
        argument_types = ['IPCTypes.TestPoint?'] * len(arguments)
        for block in [
            wrapped_swift_list('        ', 'typealias Reply = ', ['%s: IPCTypes.TestPoint?' % name for name in replies]),
            wrapped_swift_list('        ', 'typealias Handler = ', argument_types, ' throws(IPCHandlerError) -> Reply'),
            wrapped_swift_list('        ', 'typealias HandlerWithConnection<Connection> = ', ['Connection'] + argument_types, ' throws(IPCHandlerError) -> Reply'),
            wrapped_swift_list('        ', 'typealias AsyncHandler = ', argument_types, ' async throws(IPCHandlerError) -> Reply'),
            wrapped_swift_list('        ', 'typealias AsyncHandlerWithConnection<Connection> = ', ['Connection'] + argument_types, ' async throws(IPCHandlerError) -> Reply'),
            wrapped_swift_list('        ', 'init', ['%s: IPCTypes.TestPoint?' % name for name in arguments], ' {'),
            wrapped_swift_list('            ', 'self.init', ['%s: %s' % (name, name) for name in arguments]),
            wrapped_swift_list('            ', 'try handler', ['self.%s' % name for name in arguments]),
            wrapped_swift_list('            ', 'try await handler', ['self.%s' % name for name in arguments]),
            wrapped_swift_list('            ', '', ['%s: try IPCWire.StdOptional<IPCWire.CxxName.WebKit_TestPoint>.decode(from: &decoder)' % name for name in replies]),
        ]:
            self.assertIn(block, contents)
        self.assertIn('        typealias Reply = (found: Bool, cached: Bool)\n', contents)
        self.assertIn('            (found: try IPCWire.Boolean.decode(from: &decoder), cached: try IPCWire.Boolean.decode(from: &decoder))\n', contents)

    def test_conditional_message(self):
        contents = generate_swift_ipc_messages(['Load()', '#if ENABLE(ONE)', 'Store(uint32_t value)', '#endif'])
        self.assertIn('\n    #if ENABLE_ONE\n    struct Store: IPCMessageWithoutReply {\n', contents)
        self.assertIn('\n    }\n    #endif\n}\n', contents)

    def test_messages_declared_more_than_once(self):
        error = 'ERROR: TestWithSwiftIPC::%s: a Swift IPC message can be declared only once, so that its arguments cannot depend on a condition'
        for name, messages_in in [
            ('Store', ['#if ENABLE(ONE)', 'Store(uint32_t value)', '#endif', '#if ENABLE(TWO)', 'Store(uint64_t value)', '#endif']),
            ('Store', ['#if ENABLE(ONE)', 'Store(uint32_t value) -> (bool stored)', '#endif', '#if !ENABLE(ONE)', 'Store(uint32_t value) -> (uint32_t count)', '#endif']),
            ('Store', ['Store(uint32_t value)', 'Load()', 'Store(uint32_t value)']),
            # The global model adds a StoreReply message for the reply, so a message of that name would be a second one.
            ('StoreReply', ['Store(uint32_t value) -> (bool stored)', 'StoreReply(bool stored)']),
        ]:
            for extended_attributes in ('Swift=TEST_FEATURE, ExceptionForEnabledBy', 'SwiftMessages, ExceptionForEnabledBy'):
                self.assertGenerationError(error % name, messages_in, extended_attributes=extended_attributes)
            with self.assertRaises(Exception, msg=messages_in) as context:
                generate_swift_ipc_dispatch(messages_in)
            self.assertEqual(str(context.exception), error % name)
        # The global model's StoreReply is not a second declaration of Store.
        self.assertIn('    struct Store: IPCMessageWithReply {\n', generate_swift_ipc_messages(['#if ENABLE(ONE)', 'Store(uint32_t value) -> (bool stored)', '#endif']))

    # The next two state what the bytes depend on, so that regenerated expected files cannot change it unnoticed. The names are not in sorted order.
    def test_arguments_and_replies_are_coded_in_declaration_order(self):
        contents = generate_swift_ipc_messages(['Store(uint8_t zulu, uint32_t alpha, uint16_t mike) -> (uint16_t yankee, uint8_t bravo, uint32_t november)'])
        lines = [line.strip() for line in contents.splitlines()]
        self.assertEqual([line for line in lines if line.startswith('let ')], [
            'let zulu = try IPCWire.Scalar<UInt8>.decode(from: &decoder)',
            'let alpha = try IPCWire.Scalar<UInt32>.decode(from: &decoder)',
            'let mike = try IPCWire.Scalar<UInt16>.decode(from: &decoder)',
        ])
        self.assertEqual([line for line in lines if line.endswith(', to: &encoder)')], [
            'IPCWire.Scalar<UInt8>.encode(self.zulu, to: &encoder)',
            'IPCWire.Scalar<UInt32>.encode(self.alpha, to: &encoder)',
            'IPCWire.Scalar<UInt16>.encode(self.mike, to: &encoder)',
            'IPCWire.Scalar<UInt16>.encode(reply.yankee, to: &encoder)',
            'IPCWire.Scalar<UInt8>.encode(reply.bravo, to: &encoder)',
            'IPCWire.Scalar<UInt32>.encode(reply.november, to: &encoder)',
        ])
        self.assertEqual(re.findall(r'(\w+): try IPCWire\.Scalar<(\w+)>\.decode\(from: &decoder\)', contents), [('yankee', 'UInt16'), ('bravo', 'UInt8'), ('november', 'UInt32')])

    def test_message_numbers_are_those_of_the_message_names_header(self):
        receivers = [parse_receiver(name) for name in _test_receiver_names]
        global_model = model.generate_global_model(receivers)
        header = messages.generate_message_names_header(global_model)
        enumerators = header[header.index('enum class MessageName'):]
        numbers = dict(re.findall(r'^    (\w+) = (\d+),$', enumerators[:enumerators.index('};')], re.MULTILINE))
        checked = []
        for receiver in receivers:
            if not receiver.swift_ipc_messages:
                continue
            contents = messages.generate_swift_ipc_messages(receiver, messages.get_message_numbers(global_model))
            for block in contents.split('\n    struct ')[1:]:
                name = block.split(':')[0].strip('`')
                self.assertEqual(re.findall(r'static var name: IPCMessageName \{ IPCMessageName\(rawValue: (\d+)\) \}', block), [numbers['%s_%s' % (receiver.name, name)]])
                reply_numbers = re.findall(r'static var replyName: IPCMessageName \{ IPCMessageName\(rawValue: (\d+)\) \}', block)
                self.assertEqual(reply_numbers, [numbers['%s_%sReply' % (receiver.name, name)]] if ': IPCMessageWithReply {' in block.splitlines()[0] else [])
                checked.append(name)
        self.assertGreater(len(checked), 20)


def swift_handle_call(handle, name, handler):
    """The dispatch's call to a handler, on one line if it fits."""
    arguments = ['TestWithSwiftIPCMessages.%s.self' % name, 'TestWithSwiftIPCMessages.%s.bind(self.%s, to: message.connection)' % (name, handler)]
    line = '            message.%s(%s)' % (handle, ', '.join(arguments))
    return line + '\n' if len(line) <= 140 else wrapped_swift_list('            ', 'message.%s' % handle, arguments)


def generate_swift_ipc_dispatch(messages_in, **kwargs):
    receiver = parse_swift_ipc_receiver(messages_in, **kwargs)
    return messages.generate_swift_ipc_dispatch(receiver, messages.get_receiver_numbers(model.generate_global_model([receiver])))


class SwiftIPCDispatchTest(unittest.TestCase):
    def assertGenerationError(self, expected_error, messages_in, **kwargs):
        with self.assertRaises(Exception) as context:
            generate_swift_ipc_dispatch(messages_in, **kwargs)
        self.assertEqual(str(context.exception), expected_error)

    def test_receiver_number(self):
        receivers = model.generate_global_model([parse_swift_ipc_receiver(['Store(uint32_t value)'])])
        self.assertEqual(messages.get_receiver_numbers(receivers), {'TestWithSwiftIPC': 1, 'IPC': 2})
        self.assertIn('    nonisolated static var receiverName: IPCReceiverName { IPCReceiverName(rawValue: 1) }\n', messages.generate_swift_ipc_dispatch(receivers[1], messages.get_receiver_numbers(receivers)))

    def test_missing_receiver_number(self):
        with self.assertRaises(Exception) as context:
            messages.generate_swift_ipc_dispatch(parse_swift_ipc_receiver(['Store(uint32_t value)']), {})
        self.assertEqual(str(context.exception), 'ERROR: TestWithSwiftIPC: there is no number for ReceiverName::TestWithSwiftIPC: '
                                                 'number the receivers of the global model, from model.generate_global_model()')

    def test_handler_names(self):
        contents = generate_swift_ipc_dispatch(['Where()', 'URLChanged(String url)', 'GPUProcessExited()', 'Default() -> (bool default)'])
        for line in [
            '        // func `where`() [async] [throws(IPCHandlerError)]\n',
            swift_handle_call('handle', 'Where', '`where`'),
            swift_handle_call('handle', 'URLChanged', 'urlChanged'),
            swift_handle_call('handle', 'GPUProcessExited', 'gpuProcessExited'),
            '        // func `default`() [async] [throws(IPCHandlerError)] -> Bool\n',
            swift_handle_call('handleWithReply', 'Default', '`default`'),
        ]:
            self.assertIn(line, contents)

    def test_same_message_under_different_conditions(self):
        self.assertGenerationError('ERROR: TestWithSwiftIPC::Store: a Swift IPC message can be declared only once, so that its arguments cannot depend on a condition',
                                   ['#if ENABLE(ONE)', 'Store(uint32_t value)', '#endif', '#if ENABLE(TWO)', 'Store(uint64_t value)', '#endif'])

    def test_long_handle_call(self):
        name = 'WithAMessageNameLongEnoughToWrapTheHandleCall'
        contents = generate_swift_ipc_dispatch(['%s() -> ()' % name, 'Short() -> ()'])
        assertSwiftLinesFit(self, contents)
        self.assertIn('''
            message.handleWithReply(
                TestWithSwiftIPCMessages.WithAMessageNameLongEnoughToWrapTheHandleCall.self,
                TestWithSwiftIPCMessages.WithAMessageNameLongEnoughToWrapTheHandleCall.bind(
                    self.withAMessageNameLongEnoughToWrapTheHandleCall,
                    to: message.connection
                )
            )
''', contents)
        self.assertIn(swift_handle_call('handleWithReply', 'Short', 'short'), contents)

    def test_enabled_by_guards(self):
        long_features = ['%sFeatureWithALongNameEnabled' % ordinal for ordinal in _ordinals[:3]]
        contents = generate_swift_ipc_dispatch([
            '[EnabledBy=OneEnabled] Short()',
            '[EnabledBy=TestMessageFeatureEnabled || TestOtherFeatureEnabled] Medium()',
            '[EnabledBy=%s] Long()' % ' && '.join(feature[0].upper() + feature[1:] for feature in long_features),
        ], extended_attributes='Swift=TEST_FEATURE, EnabledBy=TestReceiverFeatureEnabled && TestOtherFeatureEnabled')
        assertSwiftLinesFit(self, contents)
        for block in [
            '        guard message.isEnabled(.testReceiverFeatureEnabled) && message.isEnabled(.testOtherFeatureEnabled) else {\n'
            '            return message.disabledMessage()\n'
            '        }\n'
            '        switch message.name {\n',
            '            guard message.isEnabled(.oneEnabled) else { return message.disabledMessage() }\n',
            '            guard message.isEnabled(.testMessageFeatureEnabled) || message.isEnabled(.testOtherFeatureEnabled) else {\n'
            '                return message.disabledMessage()\n'
            '            }\n',
            '            guard\n'
            '                message.isEnabled(.firstFeatureWithALongNameEnabled)\n'
            '                    && message.isEnabled(.secondFeatureWithALongNameEnabled)\n'
            '                    && message.isEnabled(.thirdFeatureWithALongNameEnabled)\n'
            '            else { return message.disabledMessage() }\n',
        ]:
            self.assertIn(block, contents)

    def test_enabled_by_guard_boundaries(self):
        indentation = ' ' * 12
        body = 'return message.disabledMessage()'

        def guard(*preferences):
            return messages._swift_ipc_enabled_by_guard(indentation, list(preferences), '||').splitlines()

        def preference(length):
            return 'P' + 'x' * (length - 1)

        # Each layout is kept while its first line fits, so a first line of exactly 140 columns keeps it.
        one_line = 140 - len(guard(preference(1))[0]) + 1
        self.assertEqual([len(line) for line in guard(preference(one_line))], [140])
        lines = guard(preference(one_line + 1))
        self.assertEqual([len(lines[0])] + lines[1:], [141 - len(' %s }' % body), indentation + '    ' + body, indentation + '}'])
        second_layout = 140 - len(guard('First', preference(1))[0]) + len(' %s }' % body) + 1
        lines = guard('First', preference(second_layout))
        self.assertEqual([len(lines[0])] + lines[1:], [140, indentation + '    ' + body, indentation + '}'])
        self.assertEqual(guard('First', preference(second_layout + 1))[0], indentation + 'guard')

    def test_conditional_message(self):
        contents = generate_swift_ipc_dispatch(['Load()', '#if ENABLE(ONE)', 'Store(uint32_t value)', '#endif'])
        self.assertIn(swift_handle_call('handle', 'Load', 'load') +
                      '        #if ENABLE_ONE\n'
                      '        // func store(_: UInt32) [async] [throws(IPCHandlerError)]\n'
                      '        case TestWithSwiftIPCMessages.Store.name:\n'
                      + swift_handle_call('handle', 'Store', 'store') +
                      '        #endif\n'
                      '        default:\n', contents)

    # The next five state what a dispatch handles and refuses, so that regenerated expected files cannot change it unnoticed.
    def test_unknown_messages_are_refused(self):
        receivers = [parse_receiver(name) for name in _test_receiver_names]
        receiver_numbers = messages.get_receiver_numbers(model.generate_global_model(receivers))
        dispatches = [messages.generate_swift_ipc_dispatch(receiver, receiver_numbers) for receiver in receivers if receiver.is_swift_ipc_receiver()]
        self.assertEqual(len(dispatches), 3)
        for contents in dispatches + [generate_swift_ipc_dispatch(['Notify()'])]:
            lines = contents.splitlines()
            self.assertEqual(lines.count('        default:'), 1)
            default = lines.index('        default:')
            self.assertEqual(lines[default + 1:default + 4], ['            message.unknownMessage()', '        }', '    }'])

    def test_cases_are_the_declared_messages(self):
        # The global model adds StoreReply, which is a message's reply and no message of the receiver's.
        contents = generate_swift_ipc_dispatch(['Store(uint32_t value) -> (bool stored)', 'Notify()', 'Load() -> (bool found) Synchronous'])
        self.assertEqual(re.findall(r'^        case TestWithSwiftIPCMessages\.(\S+)\.name:$', contents, re.MULTILINE), ['Store', 'Notify', 'Load'])

    def test_enabled_by_guards_of_messages_with_replies(self):
        contents = generate_swift_ipc_dispatch(['[EnabledBy=LoadEnabled] Load() -> (bool found)', '[EnabledBy=FetchEnabled] Fetch() -> (bool found) Synchronous'],
                                               extended_attributes='Swift=TEST_FEATURE')
        for name, handler, feature in (('Load', 'load', 'loadEnabled'), ('Fetch', 'fetch', 'fetchEnabled')):
            self.assertIn('        case TestWithSwiftIPCMessages.%s.name:\n'
                          '            guard message.isEnabled(.%s) else { return message.disabledMessage() }\n' % (name, feature)
                          + swift_handle_call('handleWithReply', name, handler), contents)

    def test_receiver_enabled_by_any_of_its_preferences(self):
        contents = generate_swift_ipc_dispatch(['Notify()'], extended_attributes='Swift=TEST_FEATURE, EnabledBy=OneEnabled || TwoEnabled')
        self.assertIn('        guard message.isEnabled(.oneEnabled) || message.isEnabled(.twoEnabled) else { return message.disabledMessage() }\n'
                      '        switch message.name {\n', contents)

    def test_conditional_receiver(self):
        contents = generate_swift_ipc_dispatch(['Notify()'], receiver_condition='ENABLE(TEST_CONDITION)')
        self.assertIn('//\n\n#if compiler(>=6.5)\n#if ENABLE_TEST_FEATURE\n#if ENABLE_TEST_CONDITION\n\nextension TestWithSwiftIPC {\n', contents)
        self.assertTrue(contents.endswith('}\n\n#endif\n#endif\n#endif\n'), contents[-60:])

    def test_receiver_transport(self):
        self.assertIn('    func didReceive(_ message: inout IPCIncomingMessage<Transport>) {\n', generate_swift_ipc_dispatch(['Notify()']))

    def test_unsupported_attribute(self):
        self.assertGenerationError("ERROR: TestWithSwiftIPC::Store: 'Validator=isValidStore' is not supported by a Swift receiver", ['[Validator=isValidStore] Store(uint32_t value)'])

    def test_reply_callback_thread_attributes(self):
        messages_in = ['Load(uint32_t key) -> (bool found)', 'Store(uint32_t value) -> ()']
        for attribute in ('MainThreadCallback', 'AnyThread'):
            with_attribute = ['%s %s' % (message, attribute) for message in messages_in]
            self.assertEqual(generate_swift_ipc_messages(with_attribute), generate_swift_ipc_messages(messages_in))
            self.assertEqual(generate_swift_ipc_dispatch(with_attribute), generate_swift_ipc_dispatch(messages_in))

    def test_shared_preferences_needs_connection(self):
        # Swift dispatch already reads the preferences of the connection that a message came on.
        messages_in = ['[EnabledBy=StoreEnabled] Store(uint32_t value)', '[EnabledBy=LoadEnabled && FetchEnabled] Load() -> (bool found)']
        without_attribute = {'extended_attributes': 'Swift=TEST_FEATURE'}
        with_attribute = {'extended_attributes': 'Swift=TEST_FEATURE, SharedPreferencesNeedsConnection'}
        self.assertEqual(generate_swift_ipc_messages(messages_in, **with_attribute), generate_swift_ipc_messages(messages_in, **without_attribute))
        self.assertEqual(generate_swift_ipc_dispatch(messages_in, **with_attribute), generate_swift_ipc_dispatch(messages_in, **without_attribute))
        features = [model.generate_global_model([parse_swift_ipc_receiver(messages_in, **attributes)]) for attributes in (with_attribute, without_attribute)]
        self.assertEqual(*[messages.generate_swift_ipc_features(receivers) for receivers in features])
        self.assertIn('    static var storeEnabled: IPCFeature', messages.generate_swift_ipc_features(features[0]))

    def test_unmappable_message_condition(self):
        self.assertGenerationError("ERROR: TestWithSwiftIPC::Store: 'OS(DARWIN)' cannot be evaluated in Swift: OS() is not available there.",
                                   ['#if OS(DARWIN)', 'Store(uint32_t value)', '#endif'])

    def test_reserved_message_name(self):
        for name in ('Self', 'self', 'Message', 'message', 'WTF', 'IPCDecoder'):
            self.assertGenerationError("ERROR: TestWithSwiftIPC::%s: a Swift IPC message cannot be named '%s'" % (name, name), ['%s()' % name])

    def test_string_arguments_need_no_import(self):
        contents = generate_swift_ipc_dispatch(['Store(String text) -> (std::optional<String> previous)', 'Load(Vector<String> keys)'])
        self.assertIn('        // func store(_: WTF.String) [async] [throws(IPCHandlerError)] -> WTF.String?\n', contents)
        self.assertIn('        // func load(_: [WTF.String]) [async] [throws(IPCHandlerError)]\n', contents)
        # Only the comments name the type: the code leaves it to the handler and the message type.
        self.assertEqual([line for line in contents.splitlines() if 'String' in line.split('//')[0]], [])
        self.assertEqual(re.findall(r'^import\b', contents, re.MULTILINE), [])
        self.assertIn('//\n\n#if compiler(>=6.5)\n#if ENABLE_TEST_FEATURE\n\nextension TestWithSwiftIPC {\n', contents)


class SwiftIPCFeaturesTest(unittest.TestCase):
    def assertFeatures(self, receivers, expected_features):
        receivers = model.generate_global_model(receivers)
        self.assertEqual(messages.get_swift_ipc_features(receivers), expected_features)
        swift = messages.generate_swift_ipc_features(receivers)
        cpp = messages.generate_swift_ipc_features_implementation(receivers)
        for index, (name, condition) in enumerate(expected_features):
            self.assertIn('    static var %s: IPCFeature { IPCFeature(index: %d) }\n' % (name, index), swift)
            self.assertRegex(cpp, r'\n#if %s\n(    case \d+:\n        return preferences\.\w+;\n)*    case %d:\n        return preferences\.%s;\n'
                             % (re.escape(condition), index, name))
        self.assertEqual(swift.count('IPCFeature(index:'), len(expected_features))
        self.assertEqual(cpp.count('    case '), len(expected_features))

    def test_order_and_numbers(self):
        receiver = parse_swift_ipc_receiver(['[EnabledBy=ZebraEnabled] Store()', '[EnabledBy=AlphaEnabled || MiddleEnabled] Load()'],
                                            extended_attributes='Swift=TEST_FEATURE, EnabledBy=BetaEnabled')
        self.assertFeatures([receiver], [(name, 'ENABLE(TEST_FEATURE)') for name in ('alphaEnabled', 'betaEnabled', 'middleEnabled', 'zebraEnabled')])

    def test_preference_of_two_receivers(self):
        self.assertFeatures([
            parse_swift_ipc_receiver(['[EnabledBy=SharedEnabled] Store()', '[EnabledBy=SharedEnabled] Load()'], receiver_name='TestWithSwiftIPCFirst'),
            parse_swift_ipc_receiver(['Load()'], extended_attributes='Swift=OTHER_FEATURE, EnabledBy=SharedEnabled', receiver_name='TestWithSwiftIPCSecond'),
        ], [('sharedEnabled', 'ENABLE(OTHER_FEATURE) || ENABLE(TEST_FEATURE)')])

    def test_conditions(self):
        self.assertFeatures([
            parse_swift_ipc_receiver([
                '#if ENABLE(TEST_CONDITION)',
                '[EnabledBy=ConditionalEnabled] Store()',
                '[EnabledBy=AlwaysEnabled] Load()',
                '#endif',
                '[EnabledBy=AlwaysEnabled] Flush()',
                '#if ENABLE(ONE) || ENABLE(TWO)',
                '[EnabledBy=EitherEnabled] Draw()',
                '#endif',
            ], extended_attributes='Swift=OTHER_FEATURE, ExceptionForEnabledBy', receiver_condition='ENABLE(GPU_PROCESS)', receiver_name='TestWithSwiftIPCFirst'),
            parse_swift_ipc_receiver(['[EnabledBy=ConditionalEnabled] Store()'], receiver_condition='ENABLE(TEST_FEATURE)', receiver_name='TestWithSwiftIPCSecond'),
        ], [
            ('alwaysEnabled', 'ENABLE(OTHER_FEATURE) && ENABLE(GPU_PROCESS)'),
            ('conditionalEnabled', 'ENABLE(TEST_FEATURE) || (ENABLE(OTHER_FEATURE) && ENABLE(GPU_PROCESS) && ENABLE(TEST_CONDITION))'),
            ('eitherEnabled', 'ENABLE(OTHER_FEATURE) && ENABLE(GPU_PROCESS) && (ENABLE(ONE) || ENABLE(TWO))'),
        ])

    def test_receivers_without_swift_dispatch(self):
        self.assertFeatures([
            parse_swift_ipc_receiver(['[EnabledBy=StoreEnabled] Store()'], extended_attributes='SwiftMessages, EnabledBy=ReceiverEnabled', receiver_name='TestWithSwiftIPCMessagesOnly'),
            parse_swift_ipc_receiver(['[EnabledBy=StoreEnabled] Store()'], extended_attributes='EnabledBy=ReceiverEnabled', receiver_name='TestWithoutSwiftIPC'),
            parse_swift_ipc_receiver(['[EnabledBy=StoreEnabled] Store()'], extended_attributes='SwiftReceiver, EnabledBy=ReceiverEnabled', receiver_name='TestWithSwift'),
        ], [])

    def test_keyword_names(self):
        # Keywords in Swift only, because the generated C++ names the same members.
        receiver = parse_swift_ipc_receiver(['[EnabledBy=Self] Store()', '[EnabledBy=Init || In] Load()', '[EnabledBy=Is && TypeEnabled] Flush()'], extended_attributes='Swift=TEST_FEATURE')
        receivers = model.generate_global_model([receiver])
        self.assertEqual([name for name, _ in messages.get_swift_ipc_features(receivers)], ['in', 'init', 'is', 'self', 'typeEnabled'])
        swift = messages.generate_swift_ipc_features(receivers)
        for index, name in enumerate(['`in`', '`init`', '`is`', '`self`', 'typeEnabled']):
            self.assertIn('    static var %s: IPCFeature { IPCFeature(index: %d) }\n' % (name, index), swift)
        dispatch = messages.generate_swift_ipc_dispatch(receiver, messages.get_receiver_numbers(receivers))
        self.assertIn('            guard message.isEnabled(.`self`) else { return message.disabledMessage() }\n', dispatch)
        self.assertIn('            guard message.isEnabled(.`init`) || message.isEnabled(.`in`) else { return message.disabledMessage() }\n', dispatch)
        self.assertIn('            guard message.isEnabled(.`is`) && message.isEnabled(.typeEnabled) else { return message.disabledMessage() }\n', dispatch)
        self.assertIn('        return preferences.self;\n', messages.generate_swift_ipc_features_implementation(receivers))

    def test_acronym_names(self):
        # The members of SharedPreferencesForWebProcess, which GeneratePreferences.rb names by lowering a leading acronym whole.
        receiver = parse_swift_ipc_receiver(['[EnabledBy=IPCTestingAPIEnabled] Store()', '[EnabledBy=HTTPEquivEnabled || VP9DecoderEnabled] Load()',
                                             '[EnabledBy=CSSOMViewEnabled && WebGPUEnabled] Flush()'])
        self.assertFeatures([receiver], [(name, 'ENABLE(TEST_FEATURE)') for name in ('cssOMViewEnabled', 'httpEquivEnabled', 'ipcTestingAPIEnabled', 'vp9DecoderEnabled', 'webGPUEnabled')])
        cpp_receiver = parser.parse(StringIO('messages -> TestWithAcronymPreference {\n    [EnabledBy=IPCTestingAPIEnabled] Store()\n}\n'))
        model.generate_global_model([cpp_receiver])
        self.assertIn('if (!(sharedPreferences && sharedPreferences->ipcTestingAPIEnabled)) {\n', messages.generate_message_handler(cpp_receiver))

    def test_every_acronym_name(self):
        for preference, member in [
            ('VP9DecoderEnabled', 'vp9DecoderEnabled'),
            ('CSSOMViewEnabled', 'cssOMViewEnabled'),
            ('DOMTestingAPIsEnabled', 'domTestingAPIsEnabled'),
            ('DNSPrefetchingEnabled', 'dnsPrefetchingEnabled'),
            ('FTPEnabled', 'ftpEnabled'),
            ('ICECandidateFilteringEnabled', 'iceCandidateFilteringEnabled'),
            ('IPCTestingAPIEnabled', 'ipcTestingAPIEnabled'),
            ('PDFJSViewerEnabled', 'pdfJSViewerEnabled'),
            ('SVGTextEnabled', 'svgTextEnabled'),
            ('XSSAuditorEnabled', 'xssAuditorEnabled'),
            ('HTTPEquivEnabled', 'httpEquivEnabled'),
            ('HTTPSByDefaultEnabled', 'httpSByDefaultEnabled'),
            ('WebGPUEnabled', 'webGPUEnabled'),
        ]:
            self.assertEqual(messages.shared_preference_name(preference), member)

    def test_no_features(self):
        receivers = model.generate_global_model([parse_swift_ipc_receiver(['Store()'])])
        self.assertEqual(messages.get_swift_ipc_features(receivers), [])
        self.assertIn('\n\nextension IPCFeature {\n}\n\n', messages.generate_swift_ipc_features(receivers))
        self.assertIn('\n{\n    UNUSED_PARAM(preferences);\n    UNUSED_PARAM(feature);\n    return false;\n}\n', messages.generate_swift_ipc_features_implementation(receivers))


def parse_sys_argv():
    global reset_results
    for index, arg in enumerate(sys.argv[1:]):
        if arg in ('-r', '--r', '--reset', '--reset-results') or '--reset-results'.startswith(arg):
            reset_results = True
            del sys.argv[index + 1]
            break

    for index, arg in enumerate(sys.argv[1:]):
        if arg in ('-h', '--h', '--help') or '--help'.startswith(arg):
            print('''
Custom Options:
  -r, --reset-results  Reset expected results for {script_name}
'''.format(script_name=os.path.basename(__file__)))
            break


if __name__ == '__main__':
    parse_sys_argv()
    unittest.main()
