#!/usr/bin/env python3
#
# Copyright (C) 2010 Apple Inc. All rights reserved.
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

from __future__ import with_statement
import argparse
import glob
import io
import os
import re
import sys

import webkit.messages
import webkit.parser
import webkit.model
from webkit.output import write_output


def find_additions_fragment(receiver_name, additions_dirs):
    for additions_dir in additions_dirs:
        path = os.path.join(additions_dir, '%sAdditions.messages.in' % receiver_name)
        if os.path.exists(path):
            return path
    return None


def splice_additions(source_file, receiver_name, additions_dirs):
    fragment_path = find_additions_fragment(receiver_name, additions_dirs)
    if not fragment_path:
        return source_file

    lines = source_file.readlines()
    closing_brace = None
    for index in reversed(range(len(lines))):
        if lines[index].strip() == '}':
            closing_brace = index
            break
    if closing_brace is None:
        sys.stderr.write("Error: no closing brace in %s to splice %s into\n" % (source_file.name, fragment_path))
        sys.exit(1)

    with open(fragment_path) as fragment_file:
        fragment_lines = [line for line in fragment_file.readlines()
                          if not line.startswith('#') or line.startswith(('#if', '#else', '#endif'))]

    return io.StringIO(''.join(lines[:closing_brace] + fragment_lines + lines[closing_brace:]))


def main(argv):
    parser = argparse.ArgumentParser(description='Generate message receivers from input files')
    parser.add_argument('base_dir', help='Base directory for message receiver files')
    parser.add_argument('message_receivers', nargs='+', help='Message receiver files to process')
    parser.add_argument('--output-dir', help='Directory for output files')
    parser.add_argument('--preserve-subdirs', action='store_true',
                        help='Write *MessageReceiver.cpp to a subdirectory mirroring the .messages.in path')
    parser.add_argument('--output-sources', metavar='FILE',
                        help='Write a unified-source list of generated *MessageReceiver.cpp paths to FILE')
    parser.add_argument('--additions-dir', action='append', default=[], metavar='DIR',
                        help='Directory to search for <Receiver>Additions.messages.in fragments. May be repeated; '
                             'the first directory containing a given fragment wins.')
    parser.add_argument('--write-if-changed', action='store_true',
                        help='Do not rewrite output files whose contents did not change, so that build systems that check '
                             'whether outputs changed (like ninja\'s restat) do not rebuild their dependents.')

    args = parser.parse_args(argv[1:])

    if args.output_sources:
        attrs_by_name = {}
        for sources_txt in glob.glob(os.path.join(args.base_dir, 'Sources*.txt')):
            for line in open(sources_txt):
                m = re.match(r'^(\w+)MessageReceiver\.cpp\b\s*(.*)', line)
                if m:
                    attrs_by_name[m.group(1)] = m.group(2).strip()
        with open(args.output_sources, 'w') as f:
            for message_receiver in args.message_receivers:
                name = message_receiver.rsplit('/', 1).pop()
                receiver_dir = os.path.dirname(message_receiver) if args.preserve_subdirs else ''
                path = os.path.join(receiver_dir, '%sMessageReceiver.cpp' % name)
                attrs = attrs_by_name.get(name, '')
                f.write('%s %s\n' % (path, attrs) if attrs else '%s\n' % path)
        return 0

    receivers = []
    output_dir = args.output_dir
    base_dir = args.base_dir
    receiver_header_files = []
    receiver_dirs = {}

    for message_receiver in args.message_receivers:
        receiver_name = message_receiver.rsplit('/', 1).pop()
        if args.preserve_subdirs:
            receiver_dirs[receiver_name] = os.path.dirname(message_receiver)

        source_path = '%s/%s.messages.in' % (os.getcwd(), message_receiver)
        if not os.path.exists(source_path):
            source_path = '%s/%s.messages.in' % (base_dir, message_receiver)
        with open(source_path) as source_file:
            receiver = webkit.parser.parse(splice_additions(source_file, receiver_name, args.additions_dir))

        receiver.enforce_attribute_constraints()
        receiver.enforce_opaque_ipc_types_usage()
        receiver.enforce_untrusted_origin_usage()

        receivers.append(receiver)
        if receiver_name != receiver.name:
            sys.stderr.write("Error: %s defined in file %s/%s.messages.in instead of %s.messages.in\n" % (receiver.name, base_dir, message_receiver, receiver.name))
            sys.exit(1)

    errors = webkit.model.check_global_model_inputs(receivers)
    if errors:
        for e in errors:
            sys.stderr.write("Error: %s\n" % e)
        sys.exit(1)

    receivers = webkit.model.generate_global_model(receivers)

    if output_dir and not os.path.exists(output_dir):
        os.makedirs(output_dir)

    def output_path(filename):
        if output_dir:
            return os.path.join(output_dir, filename)
        return filename

    message_numbers = webkit.messages.get_message_numbers(receivers)
    receiver_numbers = webkit.messages.get_receiver_numbers(receivers)

    for receiver in receivers:
        if receiver.has_attribute(webkit.model.BUILTIN_ATTRIBUTE):
            continue
        receiver_dir = receiver_dirs.get(receiver.name, '')
        if receiver_dir and not os.path.isdir(output_path(receiver_dir)):
            os.makedirs(output_path(receiver_dir))
        write_output(output_path(os.path.join(receiver_dir, '%sMessageReceiver.cpp' % receiver.name)), webkit.messages.generate_message_handler(receiver), args.write_if_changed)
        if receiver.swift_receiver or receiver.swift_receiver_build_enabled_by:
            write_output(output_path('%sMessageReceiver.swift' % receiver.name), webkit.messages.generate_swift_message_handler(receiver), args.write_if_changed)
        if receiver.swift_ipc_messages:
            write_output(output_path('%sMessages.swift' % receiver.name), webkit.messages.generate_swift_ipc_messages(receiver, message_numbers), args.write_if_changed)
        if receiver.is_swift_ipc_receiver():
            write_output(output_path('%sMessageDispatch.swift' % receiver.name), webkit.messages.generate_swift_ipc_dispatch(receiver, receiver_numbers), args.write_if_changed)

        receiver_message_header = '%sMessages.h' % receiver.name
        receiver_header_files.append(receiver_message_header)
        write_output(output_path(receiver_message_header), webkit.messages.generate_messages_header(receiver), args.write_if_changed)

    write_output(output_path('MessageNames.h'), webkit.messages.generate_message_names_header(receivers), args.write_if_changed)
    write_output(output_path('MessageNames.cpp'), webkit.messages.generate_message_names_implementation(receivers), args.write_if_changed)
    write_output(output_path('MessageNamesLookup.cpp'), webkit.messages.generate_message_names_lookup_implementation(receivers), args.write_if_changed)
    for process in webkit.messages.PER_PROCESS_MESSAGE_TABLES:
        write_output(output_path('MessageNames%s.cpp' % process), webkit.messages.generate_process_message_table_implementation(receivers, process), args.write_if_changed)
    write_output(output_path('MessageArgumentDescriptions.cpp'), webkit.messages.generate_message_argument_description_implementation(receivers, receiver_header_files), args.write_if_changed)
    write_output(output_path('MessageArgumentJSValues.cpp'), webkit.messages.generate_message_argument_js_value_implementation(receivers), args.write_if_changed)
    write_output(output_path('SwiftIPCFeatures.swift'), webkit.messages.generate_swift_ipc_features(receivers), args.write_if_changed)
    write_output(output_path('SwiftIPCFeatures.h'), webkit.messages.generate_swift_ipc_features_header(receivers), args.write_if_changed)
    write_output(output_path('SwiftIPCFeatures.cpp'), webkit.messages.generate_swift_ipc_features_implementation(receivers), args.write_if_changed)

    return 0

if __name__ == '__main__':
    sys.exit(main(sys.argv))
