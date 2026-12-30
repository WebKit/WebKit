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

import glob
import os
import re
import sys
import unittest

module_directory = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.abspath(os.path.join(module_directory, os.path.pardir)))
from webkit import swift_types  # noqa: E402

tests_directory = os.path.join(module_directory, 'tests')


class SwiftTypeAndCoderTest(unittest.TestCase):
    def test_types(self):
        for cpp_type, expected in [
            ('uint32_t', ('UInt32', 'UInt32')),
            ('const String&', ('String?', 'IPCCoding.WTFString')),
            ('WebKit::IPCTesterInner', ('IPCTypes.IPCTesterInner', 'IPCTypes.CxxName.WebKit_IPCTesterInner')),
            ('struct WebKit::IPCTesterInner', ('IPCTypes.IPCTesterInner', 'IPCTypes.CxxName.WebKit_IPCTesterInner')),
            ('WebCore::PlatformEvent::Kind', ('IPCTypes.Kind', 'IPCTypes.CxxName.WebCore_PlatformEvent_Kind')),
            ('::WebGPU::IndexFormat', ('IPCTypes.IndexFormat', 'IPCTypes.CxxName.WebGPU_IndexFormat')),
            ('std::optional<::WebGPU::LoadOp>', ('IPCTypes.LoadOp?', 'IPCCoding.StdOptional<IPCTypes.CxxName.WebGPU_LoadOp>')),
            ('Vector<WebKit::IPCTesterInner>', ('[IPCTypes.IPCTesterInner]', 'IPCCoding.Vector<IPCTypes.CxxName.WebKit_IPCTesterInner>')),
            ('Vector<Ref<WebKit::Node>>', ('[IPCTypes.Node]', 'IPCCoding.Vector<IPCTypes.CxxName.WebKit_Node>')),
            ('RefPtr<WebKit::Node>', ('IPCTypes.Node?', 'IPCCoding.StdOptional<IPCTypes.CxxName.WebKit_Node>')),
            ('Markable<WebCore::FrameIdentifier>', ('IPCTypes.FrameIdentifier?', 'IPCCoding.Markable<IPCTypes.CxxName.WebCore_FrameIdentifier>')),
            ('OptionSet<WebKit::Flag>', ('IPCTypes.Flag', 'IPCTypes.CxxName.WebKit_Flag')),
            ('std::optional<Vector<String>>', ('[String?]?', 'IPCCoding.StdOptional<IPCCoding.Vector<IPCCoding.WTFString>>')),
        ]:
            self.assertEqual(swift_types.swift_type_and_coder(cpp_type), expected)

    def test_coders_without_cxx_names(self):
        self.assertEqual(swift_types.swift_type_and_coder('Vector<Ref<WebKit::Node>>', cxx_name_coders=False), ('[IPCTypes.Node]', 'IPCCoding.Vector<IPCTypes.Node>'))
        self.assertEqual(swift_types.swift_type_and_coder('WebCore::FrameIdentifier', cxx_name_coders=False), ('IPCTypes.FrameIdentifier', 'IPCTypes.FrameIdentifier'))

    def test_unmappable_types(self):
        for cpp_type in ['int', 'URL', 'WTF::URL', '::WTF::URL', 'std::monostate', '::std::monostate', 'HashMap<String, String>', 'std::pair<uint8_t, uint8_t>']:
            with self.assertRaises(swift_types.UnmappableSwiftType):
                swift_types.swift_type_and_coder(cpp_type)

    def test_cxx_name(self):
        self.assertEqual(swift_types.swift_cxx_name('WebCore::FrameIdentifier'), 'WebCore_FrameIdentifier')
        self.assertEqual(swift_types.swift_cxx_name('::WebCore::PlatformEvent::Kind'), 'WebCore_PlatformEvent_Kind')

    def test_helpers(self):
        self.assertEqual(swift_types.strip_cpp_type_decorations(' const struct WebKit::S& '), 'WebKit::S')
        self.assertEqual(swift_types.split_template_arguments('Vector<uint8_t>, HashMap<String, uint32_t>, int'), ['Vector<uint8_t>', 'HashMap<String, uint32_t>', 'int'])


class SwiftIPCTypeAndCoderTest(unittest.TestCase):
    supported_types = ('bool, fixed-width integers, size_t, float, double, String, Vector<T>, std::optional<T> and namespace-qualified types '
                       'outside WTF and std that have a Swift form')

    def test_types(self):
        for cpp_type, expected in [
            ('bool', ('Bool', 'IPCWire.Boolean')),
            ('uint8_t', ('UInt8', 'IPCWire.Scalar<UInt8>')),
            ('uint16_t', ('UInt16', 'IPCWire.Scalar<UInt16>')),
            ('uint32_t', ('UInt32', 'IPCWire.Scalar<UInt32>')),
            ('uint64_t', ('UInt64', 'IPCWire.Scalar<UInt64>')),
            ('int8_t', ('Int8', 'IPCWire.Scalar<Int8>')),
            ('int16_t', ('Int16', 'IPCWire.Scalar<Int16>')),
            ('int32_t', ('Int32', 'IPCWire.Scalar<Int32>')),
            ('int64_t', ('Int64', 'IPCWire.Scalar<Int64>')),
            ('size_t', ('UInt', 'IPCWire.Scalar<UInt>')),
            ('float', ('Float', 'IPCWire.FloatingPoint<Float>')),
            ('double', ('Double', 'IPCWire.FloatingPoint<Double>')),
            ('String', ('WTF.String', 'IPCWire.WTFString')),
            ('WTF::String', ('WTF.String', 'IPCWire.WTFString')),
            ('const String&', ('WTF.String', 'IPCWire.WTFString')),
            ('Vector<String>', ('[WTF.String]', 'IPCWire.Vector<IPCWire.WTFString>')),
            ('std::optional<String>', ('WTF.String?', 'IPCWire.StdOptional<IPCWire.WTFString>')),
            ('Vector<uint8_t>', ('[UInt8]', 'IPCWire.Vector<IPCWire.Scalar<UInt8>>')),
            ('WTF::Vector<bool>', ('[Bool]', 'IPCWire.Vector<IPCWire.Boolean>')),
            ('std::optional<double>', ('Double?', 'IPCWire.StdOptional<IPCWire.FloatingPoint<Double>>')),
            ('WebKit::TestPoint', ('IPCTypes.TestPoint', 'IPCWire.CxxName.WebKit_TestPoint')),
            ('struct WebKit::TestPoint', ('IPCTypes.TestPoint', 'IPCWire.CxxName.WebKit_TestPoint')),
            ('const enum WebKit::TestColor&', ('IPCTypes.TestColor', 'IPCWire.CxxName.WebKit_TestColor')),
            ('WebCore::PlatformEvent::Kind', ('IPCTypes.Kind', 'IPCWire.CxxName.WebCore_PlatformEvent_Kind')),
            ('::WebGPU::IndexFormat', ('IPCTypes.IndexFormat', 'IPCWire.CxxName.WebGPU_IndexFormat')),
            ('Vector<std::optional<String>>', ('[WTF.String?]', 'IPCWire.Vector<IPCWire.StdOptional<IPCWire.WTFString>>')),
            ('std::optional<Vector<const WTF::String&>>', ('[WTF.String]?', 'IPCWire.StdOptional<IPCWire.Vector<IPCWire.WTFString>>')),
            ('std::optional<Vector<Vector<::WebGPU::IndexFormat>>>', ('[[IPCTypes.IndexFormat]]?', 'IPCWire.StdOptional<IPCWire.Vector<IPCWire.Vector<IPCWire.CxxName.WebGPU_IndexFormat>>>')),
        ]:
            self.assertEqual(swift_types.swift_ipc_type_and_coder(cpp_type), expected)

    def test_unmappable_types(self):
        for cpp_type, named_type in [
            ('Markable<WebCore::FrameIdentifier>', 'Markable<WebCore::FrameIdentifier>'),
            ('Ref<WebKit::Node>', 'Ref<WebKit::Node>'),
            ('RefPtr<WebKit::Node>', 'RefPtr<WebKit::Node>'),
            ('OptionSet<WebKit::Flag>', 'OptionSet<WebKit::Flag>'),
            ('HashMap<String, String>', 'HashMap<String, String>'),
            ('std::variant<bool, String>', 'std::variant<bool, String>'),
            ('Vector<uint8_t, 4>', 'Vector<uint8_t, 4>'),
            ('IPC::Untrusted<uint32_t>', 'IPC::Untrusted<uint32_t>'),
            ('int', 'int'),
            ('const URL&', 'URL'),
            ('WTF::URL', 'WTF::URL'),
            ('::WTF::URL', '::WTF::URL'),
            ('std::monostate', 'std::monostate'),
            ('::std::monostate', '::std::monostate'),
            ('Vector<std::optional<URL>>', 'URL'),
        ]:
            with self.assertRaises(swift_types.UnmappableSwiftType, msg=cpp_type) as context:
                swift_types.swift_ipc_type_and_coder(cpp_type)
            self.assertEqual(str(context.exception), "Swift IPC messages cannot take '%s'; they take only %s." % (named_type, self.supported_types))

    def test_spans(self):
        for cpp_type in ['std::span<const uint8_t>', 'std::span<const uint8_t, 16>']:
            with self.assertRaises(swift_types.UnmappableSwiftType, msg=cpp_type) as context:
                swift_types.swift_ipc_type_and_coder(cpp_type)
            self.assertEqual(str(context.exception), "Swift IPC messages cannot take '%s' yet, because std::span is not supported; they take only %s." % (cpp_type, self.supported_types))

    def test_standard_type_names(self):
        self.assertEqual(swift_types.SWIFT_IPC_STANDARD_TYPE_NAMES, frozenset(['Bool', 'UInt8', 'UInt16', 'UInt32', 'UInt64', 'Int8', 'Int16', 'Int32', 'Int64', 'UInt', 'Float', 'Double']))

    def test_names_written_unqualified(self):
        namespaces = {swift_types.SWIFT_TYPES_NAMESPACE, swift_types.SWIFT_WTF_NAMESPACE}
        self.assertEqual(namespaces, {'IPCTypes', 'WTF'})
        cpp_types = list(swift_types._SWIFT_IPC_PRIMITIVE_TYPES) + ['String', 'Vector<std::optional<String>>', 'std::optional<Vector<WebKit::TestPoint>>']
        written = set()
        for cpp_type in cpp_types:
            written.update(re.findall(r'(?<![\w.])\w+', swift_types.swift_ipc_type_and_coder(cpp_type)[0]))
        self.assertEqual(written, swift_types.SWIFT_IPC_STANDARD_TYPE_NAMES | namespaces)
        # A bare String is WTF::String in a file that imports wtf and Swift's in one that does not, so it is never written.
        self.assertNotIn('String', written)

    def test_underscores(self):
        for cpp_type, named_type, cxx_name in [
            ('WebKit::Inner_Thing', 'WebKit::Inner_Thing', 'WebKit_Inner_Thing'),
            ('WebKit_Inner::Thing', 'WebKit_Inner::Thing', 'WebKit_Inner_Thing'),
            ('const WebKit::_Thing&', 'WebKit::_Thing', 'WebKit__Thing'),
            ('Vector<std::optional<::WebGPU_::Thing>>', '::WebGPU_::Thing', 'WebGPU__Thing'),
        ]:
            with self.assertRaises(swift_types.UnmappableSwiftType, msg=cpp_type) as context:
                swift_types.swift_ipc_type_and_coder(cpp_type)
            self.assertEqual(str(context.exception), "Swift IPC does not support '%s', because with an underscore in its qualified C++ name, its name in IPCWire.CxxName, %s, could also be another type's." % (named_type, cxx_name))
        self.assertEqual(swift_types.swift_ipc_cxx_name('::WebKit::Thing'), 'WebKit_Thing')
        self.assertEqual(swift_types.swift_type_and_coder('WebKit::Inner_Thing'), ('IPCTypes.Inner_Thing', 'IPCTypes.CxxName.WebKit_Inner_Thing'))
        self.assertEqual(swift_types.swift_cxx_name('WebKit_Inner::Thing'), 'WebKit_Inner_Thing')


class SwiftIPCNameTest(unittest.TestCase):
    def test_swift_names(self):
        self.assertEqual(swift_types.swift_ipc_name('value'), 'value')
        self.assertEqual(swift_types.swift_ipc_name('value', as_label=True), 'value')
        for keyword in ('protocol', 'in', 'as', 'is', 'init', 'self', 'where', 'func', 'var', 'let', 'import', 'extension', 'repeat', 'defer', 'guard',
                        'internal', 'subscript', 'super', 'Type', 'Self', 'Any', 'nil', 'inout', 'Protocol', 'await', 'throws', 'some'):
            self.assertEqual(swift_types.swift_ipc_name(keyword), '`%s`' % keyword)
        for keyword in ('protocol', 'in', 'as', 'is', 'init', 'var', 'let'):
            self.assertEqual(swift_types.swift_ipc_name(keyword, as_label=True), keyword)
        self.assertEqual(swift_types.swift_ipc_name('inout', as_label=True), '`inout`')


class SwiftWrappedListTest(unittest.TestCase):
    def test_lists_that_fit(self):
        self.assertEqual(swift_types.swift_wrapped_list('    ', 'init', ['a: Int', 'b: Bool'], ' {'), ['    init(a: Int, b: Bool) {'])
        self.assertEqual(swift_types.swift_wrapped_list('        ', 'self.init', []), ['        self.init()'])
        element = 'x' * (swift_types.SWIFT_LINE_LENGTH - len('f()'))
        self.assertEqual(swift_types.swift_wrapped_list('', 'f', [element]), ['f(%s)' % element])

    def test_lists_that_do_not_fit(self):
        element = 'x' * (swift_types.SWIFT_LINE_LENGTH - len('f()') + 1)
        self.assertEqual(swift_types.swift_wrapped_list('', 'f', [element]), ['f(', '    %s' % element, ')'])
        elements = ['argument%d: value%d' % (index, index) for index in range(8)]
        self.assertEqual(swift_types.swift_wrapped_list('        ', 'typealias Handler = ', elements, ' throws(IPCHandlerError) -> Reply'),
                         ['        typealias Handler = ('] + ['            %s,' % element for element in elements[:-1]]
                         + ['            %s' % elements[-1], '        ) throws(IPCHandlerError) -> Reply'])
        self.assertEqual(swift_types.swift_wrapped_list('            ', '', elements),
                         ['            ('] + ['                %s,' % element for element in elements[:-1]] + ['                %s' % elements[-1], '            )'])


class SwiftIPCImportLinesTest(unittest.TestCase):
    def test_code_that_names_the_string_type(self):
        for line in [
            '        var text: WTF.String',
            '        typealias Reply = WTF.String?',
            '        typealias HandlerWithConnection<Connection> = (Connection, [WTF.String?]) throws(IPCHandlerError) -> Reply',
            '        init(text: WTF.String) {  // The initializer.',
        ]:
            self.assertEqual(swift_types.swift_ipc_import_lines(['enum TestMessages {', line, '}']), ['import wtf'], line)

    def test_code_that_does_not_name_the_string_type(self):
        for lines in [
            [],
            ['        var value: UInt32', '        typealias Reply = IPCTypes.TestPoint?'],
            ['        // func setLabel(_: WTF.String) [async] [throws(IPCHandlerError)]', '            message.handle(TestMessages.SetLabel.self, setLabel)'],
            ['        default:  // WTF.String'],
            ['            let text = try IPCWire.WTFString.decode(from: &decoder)'],
            ['        var text: IPCTypes.WTF.String', '        var name: NotWTF.String', '        var view: WTF.StringView'],
        ]:
            self.assertEqual(swift_types.swift_ipc_import_lines(lines), [], lines)


def swift_ipc_baseline_paths():
    paths = sorted(glob.glob(os.path.join(tests_directory, 'TestWithSwiftIPC*.swift')))
    return paths + [os.path.join(tests_directory, name) for name in ('SwiftIPCFeatures.swift', 'GeneratedIPCTypes.swift')]


class SwiftIPCBaselineLineLengthTest(unittest.TestCase):
    def test_lines_fit(self):
        paths = swift_ipc_baseline_paths()
        self.assertGreater(len(paths), 2)
        for path in paths:
            with open(path) as file:
                for number, line in enumerate(file.read().splitlines(), 1):
                    # swift-format does not report a comment line for its length.
                    if not line.lstrip().startswith('//'):
                        self.assertLessEqual(len(line), swift_types.SWIFT_LINE_LENGTH, '%s:%d' % (os.path.basename(path), number))


class SwiftIPCBaselineImportTest(unittest.TestCase):
    def test_wtf_is_imported_by_the_files_whose_code_names_its_string(self):
        importing = []
        for path in swift_ipc_baseline_paths():
            name = os.path.basename(path)
            with open(path) as file:
                lines = file.read().splitlines()
            code = [line.split('//')[0] for line in lines]
            names_string = any(re.search(r'(?<![\w.])WTF\.String\b', line) for line in code)
            self.assertEqual([line for line in code if line.startswith('import')], ['import wtf'] if names_string else [], name)
            # With wtf imported, a bare String is WTF::String, so code that meant Swift's would have to write Swift.String.
            self.assertEqual([line for line in code if re.search(r'(?<![\w.])String\b', line)], [], name)
            if not names_string:
                continue
            importing.append(name)
            # The import is inside every condition that the file puts its code under.
            index = lines.index('import wtf')
            conditions = [line for line in lines[:index] if line and not line.startswith('//')]
            self.assertTrue(conditions and all(line.startswith('#if ') for line in conditions), name)
            self.assertEqual(lines[index - 2:index + 2], [conditions[-1], '', 'import wtf', ''], name)
            self.assertEqual(lines[-len(conditions) - 1:], [''] + ['#endif'] * len(conditions), name)
        self.assertEqual(importing, ['TestWithSwiftIPCMessages.swift', 'TestWithSwiftIPCMessagesOnlyMessages.swift', 'TestWithSwiftIPCStreamMessages.swift', 'GeneratedIPCTypes.swift'])


class SwiftConditionTest(unittest.TestCase):
    def test_conditions(self):
        for condition, expected in [
            ('ENABLE(FOO)', 'ENABLE_FOO'),
            ('ENABLE(FOO) && (PLATFORM(COCOA) || !HAVE(BAR))', 'ENABLE_FOO && (WTF_PLATFORM_COCOA || !HAVE_BAR)'),
            ('USE(GLIB) || ASSERT_ENABLED', 'USE_GLIB || ASSERT_ENABLED'),
            ('!(ENABLE_FOO)', '!(ENABLE_FOO)'),
        ]:
            self.assertEqual(swift_types.swift_condition(condition), expected)

    def test_unavailable_macros(self):
        for condition, name in [
            ('CGFLOAT_IS_DOUBLE', 'CGFLOAT_IS_DOUBLE'),
            ('!RELEASE_LOG_DISABLED', 'RELEASE_LOG_DISABLED'),
            ('ENABLE(FOO) && LOG_DISABLED', 'LOG_DISABLED'),
            ('PLATFORM(MAC) && __MAC_OS_X_VERSION_MIN_REQUIRED', '__MAC_OS_X_VERSION_MIN_REQUIRED'),
            ('OS(WINDOWS)', r'OS\(\)'),
            ('defined(FOO)', r'defined\(\)'),
        ]:
            with self.assertRaisesRegex(swift_types.UnmappableSwiftCondition, r'cannot be evaluated in Swift: %s is not available there' % name):
                swift_types.swift_condition(condition)

    def test_unsupported_expressions(self):
        for condition in ['0', 'ENABLE(FOO) || 1', 'ENABLE(FOO) == 1', 'USE(FOO) && HAVE_BAR >= 2', 'ENABLE(FOO, BAR)', 'ENABLE_FOO(BAR)']:
            with self.assertRaisesRegex(swift_types.UnmappableSwiftCondition, r'cannot be evaluated in Swift'):
                swift_types.swift_condition(condition)


if __name__ == '__main__':
    unittest.main()
