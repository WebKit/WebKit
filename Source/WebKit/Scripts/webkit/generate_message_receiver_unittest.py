# Copyright (C) 2026 Apple Inc. All rights reserved.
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

# Tests which Swift IPC files generate-message-receiver.py writes, and where. messages_unittest.py checks what the
# generator functions return.
#
# Examples of how to run:
# python3 Source/WebKit/Scripts/webkit/generate_message_receiver_unittest.py
# cd Source/WebKit/Scripts && python3 -m unittest discover -p '*_unittest.py'

import glob
import importlib.util
import os
import shutil
import sys
import tempfile
import unittest

module_directory = os.path.dirname(os.path.abspath(__file__))
scripts_directory = os.path.abspath(os.path.join(module_directory, os.path.pardir))
sys.path.append(scripts_directory)
from webkit import messages, model, parser  # noqa: E402

_specification = importlib.util.spec_from_file_location('generate_message_receiver', os.path.join(scripts_directory, 'generate-message-receiver.py'))
generate_message_receiver = importlib.util.module_from_spec(_specification)
_specification.loader.exec_module(generate_message_receiver)

tests_directory = os.path.join(module_directory, 'tests')

_receiver_names = [
    'TestWithSwiftIPC',
    'TestWithSwiftIPCEnabledBy',
    'TestWithSwiftIPCMessagesOnly',
    'TestWithSwiftIPCStream',
    'TestWithoutAttributes',
    'TestWithSwift',
]

_messages_files = ['TestWithSwiftIPCEnabledByMessages.swift', 'TestWithSwiftIPCMessages.swift', 'TestWithSwiftIPCMessagesOnlyMessages.swift', 'TestWithSwiftIPCStreamMessages.swift']
_dispatch_files = ['TestWithSwiftIPCEnabledByMessageDispatch.swift', 'TestWithSwiftIPCMessageDispatch.swift', 'TestWithSwiftIPCStreamMessageDispatch.swift']
_features_files = ['SwiftIPCFeatures.cpp', 'SwiftIPCFeatures.h', 'SwiftIPCFeatures.swift']


def generate(base_directory, receiver_paths, output_directory, *options):
    return generate_message_receiver.main(['generate-message-receiver.py', base_directory] + receiver_paths + ['--output-dir', output_directory] + list(options))


def file_names(directory, pattern):
    return sorted(os.path.basename(path) for path in glob.glob(os.path.join(directory, pattern)))


def expected_contents():
    """What the generator functions return for the new files, given the same receivers as the driver."""
    receivers = []
    for name in _receiver_names:
        with open(os.path.join(tests_directory, '%s.messages.in' % name)) as file:
            receivers.append(parser.parse(file))
    receivers = model.generate_global_model(receivers)
    numbers = messages.get_message_numbers(receivers)
    receiver_numbers = messages.get_receiver_numbers(receivers)
    receivers_by_name = {receiver.name: receiver for receiver in receivers}
    contents = {
        'SwiftIPCFeatures.swift': messages.generate_swift_ipc_features(receivers),
        'SwiftIPCFeatures.h': messages.generate_swift_ipc_features_header(receivers),
        'SwiftIPCFeatures.cpp': messages.generate_swift_ipc_features_implementation(receivers),
    }
    for file_name in _messages_files:
        contents[file_name] = messages.generate_swift_ipc_messages(receivers_by_name[file_name[:-len('Messages.swift')]], numbers)
    for file_name in _dispatch_files:
        contents[file_name] = messages.generate_swift_ipc_dispatch(receivers_by_name[file_name[:-len('MessageDispatch.swift')]], receiver_numbers)
    return contents


class SwiftIPCOutputsTest(unittest.TestCase):
    def assertSwiftIPCFiles(self, directory):
        self.assertEqual(file_names(directory, '*Messages.swift'), _messages_files)
        self.assertEqual(file_names(directory, '*MessageDispatch.swift'), _dispatch_files)
        self.assertEqual(file_names(directory, 'SwiftIPCFeatures.*'), _features_files)

    def test_outputs(self):
        with tempfile.TemporaryDirectory() as output_directory:
            self.assertEqual(generate(tests_directory, _receiver_names, output_directory), 0)
            self.assertSwiftIPCFiles(output_directory)
            for file_name, contents in expected_contents().items():
                with open(os.path.join(output_directory, file_name)) as file:
                    self.assertEqual(file.read(), contents, file_name)

    def test_write_if_changed(self):
        new_files = _messages_files + _dispatch_files + _features_files
        modification_time = 946684800 * 10**9
        with tempfile.TemporaryDirectory() as output_directory:
            self.assertEqual(generate(tests_directory, _receiver_names, output_directory), 0)
            for file_name in new_files:
                os.utime(os.path.join(output_directory, file_name), ns=(modification_time, modification_time))
            self.assertEqual(generate(tests_directory, _receiver_names, output_directory, '--write-if-changed'), 0)
            for file_name in new_files:
                self.assertEqual(os.stat(os.path.join(output_directory, file_name)).st_mtime_ns, modification_time, file_name)
            # Without --write-if-changed the same files are rewritten, so the check above can fail.
            self.assertEqual(generate(tests_directory, _receiver_names, output_directory), 0)
            for file_name in new_files:
                self.assertNotEqual(os.stat(os.path.join(output_directory, file_name)).st_mtime_ns, modification_time, file_name)

    def test_preserve_subdirs(self):
        # CMakeLists.txt passes --preserve-subdirs and lists each Swift file at the top of the output directory.
        with tempfile.TemporaryDirectory() as base_directory, tempfile.TemporaryDirectory() as output_directory:
            os.mkdir(os.path.join(base_directory, 'Subdirectory'))
            for name in _receiver_names:
                shutil.copy(os.path.join(tests_directory, '%s.messages.in' % name), os.path.join(base_directory, 'Subdirectory'))
            self.assertEqual(generate(base_directory, ['Subdirectory/%s' % name for name in _receiver_names], output_directory, '--preserve-subdirs'), 0)
            self.assertSwiftIPCFiles(output_directory)
            self.assertEqual(sorted(os.listdir(os.path.join(output_directory, 'Subdirectory'))), sorted('%sMessageReceiver.cpp' % name for name in _receiver_names))


if __name__ == '__main__':
    unittest.main()
