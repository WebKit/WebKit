# Copyright (C) 2021 Apple Inc. All rights reserved.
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
# python3 Source/WebKit/Scripts/webkit/model_unittest.py
# cd Source/WebKit/Scripts && python3 -m webkit.model_unittest
# cd Source/WebKit/Scripts && python3 -m unittest discover -p '*_unittest.py'

import os
import sys
import unittest
from io import StringIO
module_directory = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.abspath(os.path.join(module_directory, os.path.pardir)))
from webkit import model  # noqa: E402
from webkit import parser  # noqa: E402


class ModelCheckTest(unittest.TestCase):

    def test_duplicate_receivers(self):
        contents = """
        [
            ExceptionForDispatchedFrom,
            ExceptionForDispatchedTo
        ]
        messages -> WebPage {
            LoadURL(String url)
        }"""
        receiver = parser.parse(StringIO(contents))
        self.assertEqual(receiver.name, 'WebPage')
        self.assertEqual(receiver.messages[0].name, 'LoadURL')

        other_contents = """
        [
            ExceptionForDispatchedFrom,
            ExceptionForDispatchedTo
        ]
        messages -> WebPage {
            LoadURL(String url)
            LoadURL2(String url)
        }"""

        other_receiver = parser.parse(StringIO(other_contents))
        self.assertEqual(other_receiver.name, 'WebPage')
        self.assertEqual(other_receiver.messages[0].name, 'LoadURL')
        self.assertEqual(other_receiver.messages[1].name, 'LoadURL2')
        errors = model.check_global_model_inputs([receiver, other_receiver])
        self.assertEqual(len(errors), 1)
        self.assertTrue("Duplicate" in errors[0])

    def test_mismatch_message_attribute_sync(self):
        contents = """
        [
            ExceptionForDispatchedFrom,
            ExceptionForDispatchedTo
        ]
        messages -> WebPage {
        #if USE(COCOA)
            LoadURL(String url) Synchronous
        #endif
        #if USE(GTK)
            LoadURL(String url)
        #endif
        }"""
        receiver = parser.parse(StringIO(contents))
        self.assertEqual(receiver.name, 'WebPage')
        self.assertEqual(receiver.messages[0].name, 'LoadURL')
        errors = model.check_global_model_inputs([receiver])
        self.assertEqual(len(errors), 1)
        self.assertTrue("attribute mismatch" in errors[0])

    def test_mismatch_message_attribute_swift_types(self):
        contents = """
        [
            ExceptionForEnabledBy,
            ExceptionForDispatchedFrom,
            ExceptionForDispatchedTo,
            SwiftReceiver
        ]
        messages -> WebPage {
        #if USE(COCOA)
            LoadURL(String url) SwiftTypes
        #endif
        #if USE(GTK)
            LoadURL(String url)
        #endif
        }"""
        receiver = parser.parse(StringIO(contents))
        errors = model.check_global_model_inputs([receiver])
        self.assertEqual(len(errors), 1)
        self.assertTrue("attribute mismatch" in errors[0])

    def test_async_reply_messages_do_not_take_swift_types(self):
        contents = """
        [
            ExceptionForEnabledBy,
            ExceptionForDispatchedFrom,
            ExceptionForDispatchedTo,
            SwiftReceiver,
            SwiftTypes
        ]
        messages -> WebPage {
            LoadURL(String url) -> (bool loaded)
        }"""
        receiver = parser.parse(StringIO(contents))
        model.generate_global_model([receiver])
        self.assertEqual([message.name for message in receiver.messages], ['LoadURL', 'LoadURLReply'])
        self.assertTrue(receiver.takes_swift_types(receiver.messages[0]))
        self.assertFalse(receiver.takes_swift_types(receiver.messages[1]))


class SwiftIPCArgumentTypesTest(unittest.TestCase):
    def test_parameter(self):
        contents = """
        [Swift=TEST_FEATURE, DispatchedFrom=WebContent, DispatchedTo=GPU]
        messages -> TestWithSwiftIPC {
            Store(uint32_t key, HashMap<String, String> values)
        }"""
        receiver = parser.parse(StringIO(contents))
        with self.assertRaises(Exception) as context:
            receiver.enforce_swift_ipc_argument_types()
        self.assertEqual(str(context.exception), "ERROR: TestWithSwiftIPC::Store: parameter 'values' of type 'HashMap<String, String>' has no Swift form: "
                         "Swift IPC messages cannot take 'HashMap<String, String>'; they take only bool, fixed-width integers, size_t, float, double, String, "
                         "Vector<T>, std::optional<T> and namespace-qualified types outside WTF and std that have a Swift form.")

    def test_reply_parameter(self):
        contents = """
        [SwiftMessages, DispatchedFrom=WebContent, DispatchedTo=GPU]
        messages -> TestWithSwiftIPC {
            Load(uint32_t key) -> (std::optional<String> value, Vector<URL> urls)
        }"""
        receiver = parser.parse(StringIO(contents))
        with self.assertRaises(Exception) as context:
            receiver.enforce_swift_ipc_argument_types()
        self.assertTrue(str(context.exception).startswith("ERROR: TestWithSwiftIPC::Load: reply parameter 'urls' of type 'Vector<URL>' has no Swift form: "
                                                          "Swift IPC messages cannot take 'URL'; "), str(context.exception))

    def test_mappable_types(self):
        contents = """
        [Swift=TEST_FEATURE, DispatchedFrom=WebContent, DispatchedTo=GPU]
        messages -> TestWithSwiftIPC {
            Store(uint32_t key, Vector<std::optional<String>> values, WebKit::TestPoint point)
            Load(uint32_t key) -> (std::optional<String> value)
            Flush() -> () Synchronous
        }"""
        receiver = parser.parse(StringIO(contents))
        model.generate_global_model([receiver])
        receiver.enforce_swift_ipc_argument_types()

    def test_receivers_without_swift_ipc_are_not_checked(self):
        for extended_attributes in ('', 'SwiftReceiver, '):
            contents = """
            [%sDispatchedFrom=WebContent, DispatchedTo=GPU]
            messages -> TestWithoutSwiftIPC {
                Store(uint32_t key, Vector<URL> values)
            }""" % extended_attributes
            receiver = parser.parse(StringIO(contents))
            receiver.enforce_swift_ipc_argument_types()


def parse_swift_ipc_receiver(extended_attributes, messages_in, receiver_attributes=''):
    return parser.parse(StringIO("""
[%s, DispatchedFrom=WebContent, DispatchedTo=GPU]
messages -> TestWithSwiftIPC %s{
    %s
}""" % (extended_attributes, receiver_attributes + ' ' if receiver_attributes else '', '\n    '.join(messages_in))))


class SwiftIPCDispatchAttributesTest(unittest.TestCase):
    def assertUnsupported(self, expected_error, *args, **kwargs):
        receiver = parse_swift_ipc_receiver(*args, **kwargs)
        with self.assertRaises(Exception) as context:
            receiver.enforce_swift_ipc_dispatch_attributes()
        self.assertEqual(str(context.exception), expected_error)

    def test_receiver_attributes(self):
        for attribute in ('NotUsingIPCConnection', 'WantsDispatchMessage', 'WantsAsyncDispatchMessage'):
            self.assertUnsupported("ERROR: TestWithSwiftIPC: '%s' is not supported by a Swift receiver" % attribute,
                                   'Swift=TEST_FEATURE, ExceptionForEnabledBy', ['Store(uint32_t value)'], receiver_attributes=attribute)
        self.assertUnsupported("ERROR: TestWithSwiftIPC: 'ReceiverName=WebFrameProxy' is not supported by a Swift receiver",
                               'Swift=TEST_FEATURE, ExceptionForEnabledBy, ReceiverName=WebFrameProxy', ['Store(uint32_t value)'])

    def test_message_attributes(self):
        for message, attribute in [
            ('[Validator=isValidStore] Store(uint32_t value)', 'Validator=isValidStore'),
            ('Store(uint32_t value) -> () CallWithReplyID', 'CallWithReplyID'),
        ]:
            self.assertUnsupported("ERROR: TestWithSwiftIPC::Store: '%s' is not supported by a Swift receiver" % attribute,
                                   'Swift=TEST_FEATURE, ExceptionForEnabledBy', ['Load()', message])

    def test_enabled_by_is_required(self):
        self.assertUnsupported("ERROR: TestWithSwiftIPC::Store: the receiver or the message must be annotated with 'EnabledBy=[FeatureFlag]' or 'ExceptionForEnabledBy'",
                               'Swift=TEST_FEATURE', ['[EnabledBy=LoadEnabled] Load()', 'Store(uint32_t value)'])
        for extended_attributes, message in [
            ('Swift=TEST_FEATURE, ExceptionForEnabledBy', 'Store(uint32_t value)'),
            ('Swift=TEST_FEATURE, EnabledBy=StoreEnabled', 'Store(uint32_t value)'),
            ('Swift=TEST_FEATURE', '[EnabledBy=StoreEnabled] Store(uint32_t value)'),
            ('Swift=TEST_FEATURE', '[ExceptionForEnabledBy] Store(uint32_t value)'),
        ]:
            parse_swift_ipc_receiver(extended_attributes, [message]).enforce_swift_ipc_dispatch_attributes()
        receiver = parser.parse(StringIO("""
[Swift=TEST_FEATURE, DispatchedFrom=UI, DispatchedTo=WebContent]
messages -> TestWithSwiftIPC {
    Store(uint32_t value)
}"""))
        receiver.enforce_swift_ipc_dispatch_attributes()
        # Only a receiver that is in the web process alone needs none, as in the C++ dispatch.
        receiver = parser.parse(StringIO("""
[Swift=TEST_FEATURE, DispatchedFrom=UI, DispatchedTo=WebContent|GPU]
messages -> TestWithSwiftIPC {
    Store(uint32_t value)
}"""))
        with self.assertRaises(Exception) as context:
            receiver.enforce_swift_ipc_dispatch_attributes()
        self.assertEqual(str(context.exception), "ERROR: TestWithSwiftIPC::Store: the receiver or the message must be annotated with 'EnabledBy=[FeatureFlag]' or 'ExceptionForEnabledBy'")

    def test_supported_attributes(self):
        receiver = parse_swift_ipc_receiver('Swift=TEST_FEATURE, EnabledBy=StoreEnabled && LoadEnabled, SharedPreferencesNeedsConnection', [
            '[EnabledBy=DrawEnabled, DeferSendingIfSuspendedWithCoalescingKeys=(x)] Draw(uint32_t x) StreamBatched NotStreamEncodable CanDispatchOutOfOrder',
            '[ExceptionForEnabledBy] Load() -> (bool loaded) Synchronous NotStreamEncodableReply AllowedWhenWaitingForSyncReply ReplyCanDispatchOutOfOrder',
            'Flush() -> () AllowedWhenWaitingForSyncReplyDuringUnboundedIPC MainThreadCallback',
            'Fetch() -> (bool fetched) AnyThread',
            '#if ENABLE(TEST_CONDITION)',
            'Store([AttributeOne] uint32_t value)',
            '#endif',
        ], receiver_attributes='Stream')
        model.generate_global_model([receiver])
        receiver.enforce_swift_ipc_dispatch_attributes()

    def test_swift_messages_alone_rejects_nothing(self):
        receiver = parse_swift_ipc_receiver('SwiftMessages, ReceiverName=WebFrameProxy, SharedPreferencesNeedsConnection, EnabledBy=StoreEnabled', [
            '[Validator=isValidStore] Store(uint32_t value) -> (bool stored) CallWithReplyID MainThreadCallback AnyThread',
        ], receiver_attributes='NotUsingIPCConnection WantsDispatchMessage WantsAsyncDispatchMessage')
        receiver.enforce_swift_ipc_dispatch_attributes()


if __name__ == '__main__':
    unittest.main()
