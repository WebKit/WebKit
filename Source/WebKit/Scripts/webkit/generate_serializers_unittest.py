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

# Tests the Swift forms of types marked [Swift] or [SwiftIPC] that generate-serializers.py generates. The other
# expected outputs in tests/ are checked by regenerating them (see tests/Makefile).
#
# Examples of how to run:
# python3 Source/WebKit/Scripts/webkit/generate_serializers_unittest.py
# cd Source/WebKit/Scripts && python3 -m unittest discover -p '*_unittest.py'

import importlib.util
import os
import re
import subprocess
import sys
import tempfile
import unittest

module_directory = os.path.dirname(os.path.abspath(__file__))
scripts_directory = os.path.abspath(os.path.join(module_directory, os.path.pardir))
sys.path.append(scripts_directory)

_specification = importlib.util.spec_from_file_location('generate_serializers', os.path.join(scripts_directory, 'generate-serializers.py'))
generate_serializers = importlib.util.module_from_spec(_specification)
_specification.loader.exec_module(generate_serializers)

tests_directory = os.path.join(module_directory, 'tests')

_identifiers = '''
template: struct WebCore::FrameIdentifierType
class WTF::ObjectIdentifier {
    uint64_t toUInt64()
}
'''


def parse(*sources):
    """Parses each source as main() parses each input file."""
    serialized_types, serialized_enums, using_statements = [], [], []
    for source in sources:
        new_types, new_enums, _, new_using_statements, _, _ = generate_serializers.parse_serialized_types(source.splitlines())
        serialized_types += new_types
        serialized_enums += new_enums
        using_statements += new_using_statements
    return generate_serializers.resolve_inheritance(serialized_types), serialized_enums, using_statements


def generate_swift(*sources):
    return generate_serializers.generate_swift(*parse(*sources))


def generate_swift_ipc_types(*sources):
    return generate_serializers.generate_swift_ipc_types(*parse(*sources))


def read_test_file(name):
    with open(os.path.join(tests_directory, name)) as file:
        return file.read()


def read_test_inputs():
    """The inputs of the expected outputs in tests/, as tests/Makefile passes them."""
    return [read_test_file('TestSerializedType.serialization.in'), read_test_file('TestSwiftIPCTypes.serialization.in')]


def enum_value_assertions(source):
    _, serialized_enums, _, _, _, _ = generate_serializers.parse_serialized_types(source.splitlines())
    return generate_serializers.swift_enum_value_assertions(serialized_enums[0])


def parse_into_bundles(sources):
    """Parses each (bundle, source) as main() parses an input file of that bundle."""
    serialized_types, serialized_enums, using_statements = [], [], []
    for bundle, source in sources:
        new_types, new_enums, _, new_using_statements, _, _ = generate_serializers.parse_serialized_types(source.splitlines())
        for item in new_types + new_enums:
            item.bundle = bundle
        serialized_types += new_types
        serialized_enums += new_enums
        using_statements += new_using_statements
    return generate_serializers.resolve_inheritance(serialized_types), serialized_enums, using_statements


def generate_into_bundles(sources):
    """GeneratedIPCTypes.swift, and the generated C++ by bundle of the (bundle, source) pairs, as main() generates them:
    None for the file of all bundles, and 'WebKitPlatform' for WebKitPlatformGeneratedSerializers."""
    serialized_types, serialized_enums, using_statements = parse_into_bundles(sources)
    swift = generate_serializers.generate_swift_ipc_types(serialized_types, serialized_enums, using_statements)
    cpp = {}
    for bundle in [bundle for bundle, _ in sources] + [None]:
        cpp[bundle] = generate_serializers.generate_impl(serialized_types, serialized_enums, [], False, [], bundle_filter=bundle)
    cpp['WebKitPlatform'] = generate_serializers.generate_impl(serialized_types, serialized_enums, [], True, [])
    return swift, cpp


class GeneratedSwiftTest(unittest.TestCase):
    def test_generated_file(self):
        self.assertEqual(generate_swift(*read_test_inputs()), read_test_file('GeneratedSerializers.swift'))

    def test_lower_camel_case(self):
        for name, expected in [('FirstValue', 'firstValue'), ('HTTPSOnly', 'httpsOnly'), ('URL', 'url'), ('A', 'a'),
                               ('RGBA8', 'rgba8'), ('alreadyLower', 'alreadyLower'), ('IPCTesterInner', 'ipcTesterInner')]:
            self.assertEqual(generate_serializers.swift_lower_camel_case(name), expected)

    def test_variant_case_names(self):
        for cpp_type, expected in [('uint64_t', 'uint64'), ('String', 'string'), ('Vector<String>', 'vectorString'),
                                   ('Vector<uint8_t>', 'vectorUInt8'), ('WebKit::IPCTesterInner', 'ipcTesterInner'),
                                   ('Ref<WebKit::Node>', 'node'), ('RefPtr<WebKit::Node>', 'refPtrNode'),
                                   ('std::optional<WebCore::FrameIdentifier>', 'optionalFrameIdentifier')]:
            self.assertEqual(generate_serializers.swift_variant_case_name(cpp_type), expected)

    def test_no_swift_types(self):
        swift = generate_swift('struct WebKit::NotSwift {\n    uint32_t value;\n}\n')
        self.assertIn('#if ENABLE_BACK_FORWARD_LIST_SWIFT || (ENABLE_IPC_TESTING_API && ENABLE_IPC_TESTING_SWIFT)\n\nimport WebKit_Internal\n\n#endif\n', swift)
        self.assertNotIn('extension', swift)

    def test_cxx_names(self):
        swift = generate_swift(_identifiers + '''
[Swift] struct WebKit::S {
    WebCore::FrameIdentifier frameID;
}
#if ENABLE(A)
[Swift, Nested] enum class WebKit::S::Kind : uint8_t {
    Value
}
#endif
''')
        self.assertIn('''    enum CxxName {
        typealias WebCore_FrameIdentifier = IPCTypes.FrameIdentifier
        typealias WebKit_S = IPCTypes.S
        #if ENABLE_A
        typealias WebKit_S_Kind = IPCTypes.Kind
        #endif
    }
''', swift)
        self.assertIn('        var frameID: IPCTypes.FrameIdentifier\n', swift)
        self.assertIn('        IPCTypes.FrameIdentifier.encode(value.frameID, to: encoder)\n', swift)

    def test_enum_value_assertions(self):
        self.assertEqual(enum_value_assertions('''
[Swift] enum class WebKit::E : uint8_t {
    A,
    B,
}
'''), [
            'static_assert(sizeof(std::underlying_type_t<WebKit::E>) == sizeof(uint8_t), "IPCTypes.E in GeneratedSerializers.swift has the size of the underlying type in .serialization.in");',
            'static_assert(!static_cast<uint8_t>(WebKit::E::A), "IPCTypes.E in GeneratedSerializers.swift numbers values in .serialization.in order");',
            'static_assert(static_cast<uint8_t>(WebKit::E::B) == 1, "IPCTypes.E in GeneratedSerializers.swift numbers values in .serialization.in order");',
        ])
        self.assertEqual(enum_value_assertions('''
[Swift, OptionSet] enum class WebKit::E : uint32_t {
    A,
    B,
}
'''), [
            'static_assert(sizeof(std::underlying_type_t<WebKit::E>) == sizeof(uint32_t), "IPCTypes.E in GeneratedSerializers.swift has the size of the underlying type in .serialization.in");',
            'static_assert(static_cast<uint32_t>(WebKit::E::A) == (1ull << 0), "IPCTypes.E in GeneratedSerializers.swift numbers values in .serialization.in order");',
            'static_assert(static_cast<uint32_t>(WebKit::E::B) == (1ull << 1), "IPCTypes.E in GeneratedSerializers.swift numbers values in .serialization.in order");',
        ])
        self.assertEqual(enum_value_assertions('''
enum class WebKit::E : uint8_t {
    A,
}
'''), [])

    def test_ref_counted_type_without_members(self):
        swift = generate_swift('[Swift, RefCounted] class WebKit::Empty {\n}\n')
        self.assertIn('    struct Empty: Sendable, Equatable {\n    }\n', swift)


class SwiftErrorTest(unittest.TestCase):
    def assertGenerationFails(self, source, message):
        with self.assertRaisesRegex(Exception, message):
            generate_swift(source)

    def test_name_collisions(self):
        self.assertGenerationFails('''
[Swift] struct WebKit::Thing {
    uint32_t value;
}
[Swift] enum class WebCore::Thing : uint8_t {
    Value
}
''', r'WebCore::Thing and WebKit::Thing would both be IPCTypes\.Thing')
        self.assertGenerationFails(_identifiers + '''
[Swift] struct WebKit::FrameIdentifier {
    uint32_t value;
}
''', r'WebCore::FrameIdentifier and WebKit::FrameIdentifier would both be IPCTypes\.FrameIdentifier')
        self.assertGenerationFails('''
[Swift] enum class WebKit::Optional : bool {
    No,
    Yes
}
''', r'WebKit::Optional cannot have a Swift form, because IPCTypes\.Optional would hide the Swift type Optional')
        self.assertGenerationFails('''
[Swift, Nested] enum class WebCore::PlatformEvent::Type : uint8_t {
    Value
}
''', r'WebCore::PlatformEvent::Type cannot have a Swift form, because Swift does not allow a type named Type')
        self.assertGenerationFails('''
[Swift] struct WebKit::CxxName {
    uint32_t value;
}
''', r'WebKit::CxxName cannot have a Swift form, because IPCTypes\.CxxName is the generated index of Swift forms by C\+\+ name')
        self.assertGenerationFails('''
[Swift] struct WebKit::Inner_Thing {
    uint32_t value;
}
[Swift] struct WebKit_Inner::Thing {
    uint32_t value;
}
''', r'WebKit::Inner_Thing and WebKit_Inner::Thing would both be IPCTypes\.CxxName\.WebKit_Inner_Thing in Swift')

    def test_identifiers_described_as_other_types(self):
        source = '''
template: struct WebCore::FrameIdentifierType
template: struct WebCore::NavigationIdentifierType
template: struct WebCore::PageIdentifierType
class WTF::ObjectIdentifier {
    uint64_t toUInt64()
}
[Alias=class ProcessQualified<NavigationIdentifierID>, CustomHeader] alias WebCore::NavigationIdentifier {
    WebCore::NavigationIdentifierID object();
    WebCore::ProcessIdentifier processIdentifier();
};
using WebCore::PageIdentifier = Variant<uint32_t, uint64_t>;
'''
        swift = generate_swift(source)
        self.assertIn('    struct FrameIdentifier: IPCObjectIdentifier {\n        let value: IPCObjectIdentifierValue\n    }\n', swift)
        self.assertNotIn('NavigationIdentifier', swift)
        self.assertNotIn('PageIdentifier', swift)
        self.assertGenerationFails(source + '''
[Swift] struct WebKit::S {
    WebCore::NavigationIdentifier navigationID;
}
''', r'member navigationID: WebCore::NavigationIdentifier has no Swift form')
        self.assertGenerationFails(source + '''
[Swift] struct WebKit::S {
    std::optional<WebCore::PageIdentifier> pageID;
}
''', r'member pageID: WebCore::PageIdentifier has no Swift form')

    def test_disallowed_member_names(self):
        for name, swift_name in [('m_Type', 'Type'), ('Protocol()', 'Protocol'), ('m_self', 'self')]:
            self.assertGenerationFails(f'''
[Swift] struct WebKit::S {{
    uint32_t {name};
}}
''', rf'member {re.escape(name)}: it would be named {swift_name} in Swift, which cannot be the name of a property')

    def test_unmappable_member_type(self):
        self.assertGenerationFails('''
[Swift] struct WebKit::S {
    int value;
}
''', r"\[Swift\] WebKit::S: member value: 'int' has no Swift form")
        self.assertGenerationFails('''
[Swift] struct WebKit::S {
    HashMap<String, String> map;
}
''', r'member map: .*HashMap<> is not supported')

    def test_member_type_without_swift_form(self):
        self.assertGenerationFails('''
struct WebKit::NotSwift {
    uint32_t value;
}
[Swift] struct WebKit::S {
    Vector<WebKit::NotSwift> values;
}
''', r'member values: WebKit::NotSwift has no Swift form')
        self.assertGenerationFails(_identifiers + '''
[Swift] struct WebKit::S {
    WebCore::FrameIdentifierType tag;
}
''', r'member tag: WebCore::FrameIdentifierType has no Swift form')

    def test_member_type_in_another_namespace(self):
        self.assertGenerationFails('''
[Swift] struct WebKit::Inner {
    uint32_t value;
}
[Swift] struct WebKit::S {
    WebCore::Inner inner;
}
''', r'member inner: WebCore::Inner would be IPCTypes\.Inner in Swift, which is the Swift form of WebKit::Inner')

    def test_ref_counted_members(self):
        self.assertGenerationFails('''
[Swift] struct WebKit::Inner {
    uint32_t value;
}
[Swift] struct WebKit::S {
    Ref<WebKit::Inner> inner;
}
''', r'WebKit::Inner must be held in a Ref or RefPtr if, and only if, it is marked \[RefCounted\]')
        self.assertGenerationFails('''
[Swift, RefCounted] class WebKit::Node {
    uint32_t value;
}
[Swift] struct WebKit::S {
    Vector<WebKit::Node> nodes;
}
''', r'WebKit::Node must be held in a Ref or RefPtr if, and only if, it is marked \[RefCounted\]')

    def test_option_set_members(self):
        self.assertGenerationFails('''
[Swift] enum class WebKit::E : uint8_t {
    Value
}
[Swift] struct WebKit::S {
    OptionSet<WebKit::E> values;
}
''', r'WebKit::E must be held in an OptionSet if, and only if, it is marked \[OptionSet\]')
        self.assertGenerationFails('''
[Swift, OptionSet] enum class WebKit::E : uint8_t {
    Value
}
[Swift] struct WebKit::S {
    WebKit::E value;
}
''', r'WebKit::E must be held in an OptionSet if, and only if, it is marked \[OptionSet\]')

    def test_unsupported_member_attributes(self):
        for attribute in ["Validator='value > 1'", "Precondition='isAvailable()'", 'EncodeRequestBody', 'OptionalTupleBits']:
            self.assertGenerationFails(f'''
[Swift] struct WebKit::S {{
    [{attribute}] uint32_t value;
}}
''', r'member value: types marked \[Swift\] do not support the member attribute ' + attribute.split('=')[0])
        self.assertGenerationFails('''
[Swift] struct WebKit::S {
    [OptionalTupleBit=WebKit::Change::Value] uint32_t value;
}
''', 'do not support the member attribute OptionalTupleBit')

    def test_unsupported_member_names(self):
        for name in ['functionCall().member', 'member.value', 'functionCall(argument)']:
            self.assertGenerationFails(f'''
[Swift] struct WebKit::S {{
    uint32_t {name};
}}
''', r'can only have members that are variables or member functions without arguments')

    def test_duplicate_member_names(self):
        self.assertGenerationFails('''
[Swift] struct WebKit::S {
    uint32_t m_value;
    uint32_t value();
}
''', r'\[Swift\] WebKit::S: more than one of its members would be named value in Swift')

    def test_unsupported_types(self):
        self.assertGenerationFails('''
[Swift, CustomEncoder] struct WebKit::S {
    uint32_t value;
}
''', r'types marked \[Swift\] do not support the attribute CustomEncoder')
        self.assertGenerationFails('''
[Swift, RefCounted] class WebCore::TimingFunction subclasses {
    WebCore::LinearTimingFunction,
}
''', r'types serialized as their subclasses cannot be marked \[Swift\]')
        self.assertGenerationFails('''
[Swift, Alias=class Pair<float,double>] alias WebCore::FloatPair {
    float first()
}
''', r'types marked \[Swift\] do not support the attribute Alias')
        self.assertGenerationFails('''
[Swift] CFFooRef wrapped by WebKit::FooWrapper {
}
''', r'wrapped CF types cannot be marked \[Swift\]')
        self.assertGenerationFails('''
[Swift] webkit_secure_coding NSSomeFoundationType {
    StringKey: String
}
''', r'webkit_secure_coding types cannot be marked \[Swift\]')
        self.assertGenerationFails('''
[Swift] class WebCore::RectEdges<bool> {
    bool top();
}
''', r'templates cannot be marked \[Swift\]')
        self.assertGenerationFails('''
template: class WebKit::Fabulous
[Swift] class WebKit::TemplateTest {
    bool value;
}
''', r'templates cannot be marked \[Swift\]')
        with self.assertRaisesRegex(Exception, r'\[Swift\] is not supported on wrapped types'):
            generate_swift('[Swift] NSNull wrapped by CoreIPCNull\n')
        self.assertGenerationFails('''
[Swift, CreateUsing=fromValue] struct WebKit::S {
    uint32_t value;
}
''', r'types marked \[Swift\] do not support the attribute CreateUsing, because Swift would not make the checks that the C\+\+ function may make')

    def test_parent_class(self):
        self.assertGenerationFails('''
[Swift] class WebKit::Derived : WebKit::Unknown {
    uint32_t value;
}
''', r'its parent class WebKit::Unknown is not described in a .serialization.in file')
        self.assertGenerationFails('''
class WebKit::Base {
    [Validator='value > 1'] uint32_t value;
}
[Swift] class WebKit::Derived : WebKit::Base {
    uint32_t otherValue;
}
''', r'\[Swift\] WebKit::Derived: member value: types marked \[Swift\] do not support the member attribute Validator')

    def test_conditions(self):
        self.assertGenerationFails('''
#if OS(WINDOWS)
[Swift] struct WebKit::S {
    uint32_t value;
}
#endif
''', r"\[Swift\] WebKit::S: 'OS\(WINDOWS\)' cannot be evaluated in Swift")
        for condition, name in [('CGFLOAT_IS_DOUBLE', 'CGFLOAT_IS_DOUBLE'), ('!RELEASE_LOG_DISABLED', 'RELEASE_LOG_DISABLED'), ('ENABLE(FOO) && LOG_DISABLED', 'LOG_DISABLED')]:
            self.assertGenerationFails(f'''
#if {condition}
[Swift] enum class WebKit::E : uint8_t {{
    A,
}}
#endif
''', rf'\[Swift\] WebKit::E: .*cannot be evaluated in Swift: {name} is not available there')
        # Swift does not see every macro that is true for C++, so conditions must not choose what is decoded.
        for condition in ['ENABLE(MODEL_ELEMENT_STAGE_MODE)', '!ENABLE(A)', 'defined(SOMETHING)']:
            self.assertGenerationFails(f'''
[Swift] struct WebKit::S {{
    uint32_t a;
#if {condition}
    uint32_t b;
#endif
}}
''', r'\[Swift\] WebKit::S: member b: types marked \[Swift\] cannot have conditional members')
            self.assertGenerationFails(f'''
class WebKit::Base {{
#if {condition}
    uint32_t b;
#endif
}}
[Swift] class WebKit::Derived : WebKit::Base {{
    uint32_t a;
}}
''', r'\[Swift\] WebKit::Derived: member b: types marked \[Swift\] cannot have conditional members')
            for enum_attributes in ['Swift', 'Swift, OptionSet']:
                self.assertGenerationFails(f'''
[{enum_attributes}] enum class WebKit::E : uint8_t {{
    A,
#if {condition}
    B,
#endif
    C,
}}
''', r'\[Swift\] WebKit::E: value B: enums marked \[Swift\] cannot have conditional values')
        self.assertGenerationFails('''
#if ENABLE(A)
[Swift] struct WebKit::S {
    uint32_t value;
}
#else
[Swift] struct WebKit::S {
    uint64_t value;
}
#endif
''', r'WebKit::S cannot be marked \[Swift\] and be described more than once')
        self.assertGenerationFails('''
#if !ENABLE(A)
[Swift] struct WebKit::S {
    uint32_t value;
}
#else
struct WebKit::S {
    uint64_t value;
}
#endif
''', r'WebKit::S cannot be marked \[Swift\] and be described more than once')
        swift = generate_swift('''
[Swift] struct WebKit::S {
    uint32_t value;
#if ENABLE(A)
    [NotSerialized] uint32_t cache;
#endif
}
''')
        self.assertIn('    struct S: Sendable, Equatable {\n        var value: UInt32\n    }\n', swift)

    def test_enums(self):
        self.assertGenerationFails('''
[Swift] enum class WebKit::E : bool
''', r'an enum marked \[Swift\] must list its values')
        self.assertGenerationFails('''
[Swift] enum class WebKit::E : bool {
    No,
    Yes,
    Maybe
}
''', r'a bool enum marked \[Swift\] must have exactly two values')
        self.assertGenerationFails('''
[Swift, OptionSet] enum class WebKit::E : int8_t {
    A
}
''', r'the underlying type of an OptionSet marked \[Swift\] must be unsigned')
        self.assertGenerationFails('''
[Swift] enum class WebKit::E : uint8_t {
    URL,
    Url
}
''', r'more than one of its values would be named url in Swift')
        self.assertGenerationFails('''
[Swift] enum class WebKit::E : uint8_t {
    RawValue
}
''', r'a value would be named rawValue in Swift')
        self.assertGenerationFails('''
[Swift, OptionSet] enum class WebKit::E : uint8_t {
''' + ''.join(f'    Value{index},\n' for index in range(9)) + '''}
''', r'it has more values than uint8_t has bits')
        self.assertGenerationFails('''
[Swift] enum class WebKit::E : int {
    A
}
''', r"'int' has no Swift form")
        self.assertGenerationFails('''
[Swift, Unknown] enum class WebKit::E : uint8_t {
    A
}
''', r'enums marked \[Swift\] do not support the attribute Unknown')

    def test_variants(self):
        self.assertGenerationFails('''
[Swift] using WebKit::V = Variant<
    uint32_t,
#if ENABLE(A)
    uint64_t,
#endif
    double
>;
''', r'a Variant marked \[Swift\] cannot have conditional alternatives')
        self.assertGenerationFails('''
[Swift] using WebKit::V = uint32_t;
''', r'only using statements of a Variant can be marked \[Swift\]')
        self.assertGenerationFails('''
[Swift] using WebKit::V = Variant<uint8_t, uint8_t>
''', r'more than one of its alternatives would be named uint8 in Swift')
        self.assertGenerationFails('''
[Swift] using WebKit::V = Variant<uint8_t, int>
''', r"alternative int: 'int' has no Swift form")

    def test_swift_ipc_member_types(self):
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::Inner {
    uint32_t value;
}
[Swift] struct WebKit::S {
    WebKit::Inner inner;
}
''', r'\[Swift\] WebKit::S: member inner: WebKit::Inner has no Swift form, because it is marked \[SwiftIPC\], whose Swift form only Swift IPC messages can use')


_swift_ipc_identifiers = '''
[SwiftIPC] template: struct WebCore::TestIdentifierType
class WTF::ObjectIdentifier {
    [Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)'] uint64_t toUInt64()
}
'''


class GeneratedSwiftIPCTypesTest(unittest.TestCase):
    def test_generated_file(self):
        self.assertEqual(generate_swift_ipc_types(*read_test_inputs()), read_test_file('GeneratedIPCTypes.swift'))

    def test_no_swift_ipc_types(self):
        swift = generate_swift_ipc_types('[Swift] struct WebKit::OnlySwift {\n    uint32_t value;\n}\n')
        license_lines = generate_serializers.swift_line_comments(generate_serializers._license_header)
        self.assertEqual(swift, '\n'.join(license_lines + ['', '#if compiler(>=6.5)', '#if ENABLE_SWIFT_IPC', '', '#endif', '#endif', '']))

    def test_string_members(self):
        swift = generate_swift_ipc_types('''
[SwiftIPC] struct WebKit::S {
    String text;
    Vector<String> texts;
    std::optional<String> label;
    Vector<std::optional<String>> labels;
}
''')
        # Inside the conditions, so that a file whose code is compiled out needs no module.
        self.assertIn('''//

#if compiler(>=6.5)
#if ENABLE_SWIFT_IPC

import wtf

extension IPCTypes {
    struct S: Sendable, Equatable {
        var text: WTF.String
        var texts: [WTF.String]
        var label: WTF.String?
        var labels: [WTF.String?]
    }
}
''', swift)
        self.assertEqual(len(re.findall(r'^import\b', swift, re.MULTILINE)), 1)
        self.assertIn('            let labels = try IPCWire.Vector<IPCWire.StdOptional<IPCWire.WTFString>>.decode(from: &decoder)\n', swift)
        # With wtf imported, a bare String is WTF::String, so code that meant Swift's would have to write Swift.String.
        self.assertIsNone(re.search(r'(?<![\w.])String\b', swift))

    def test_types_without_strings_do_not_import_wtf(self):
        swift = generate_swift_ipc_types(_swift_ipc_identifiers + '''
[SwiftIPC] enum class WebKit::E : uint8_t {
    A
}
[SwiftIPC] struct WebKit::S {
    uint32_t value;
    Vector<std::optional<WebKit::E>> kinds;
    WebCore::TestIdentifier owner;
}
''')
        self.assertIn('//\n\n#if compiler(>=6.5)\n#if ENABLE_SWIFT_IPC\n\nextension IPCTypes {\n', swift)
        self.assertEqual(re.findall(r'^import\b', swift, re.MULTILINE), [])

    def test_marked_identifiers_have_only_the_swift_ipc_form(self):
        source = '''
template: struct WebCore::FrameIdentifierType
[SwiftIPC] template: struct WebCore::PageIdentifierType
class WTF::ObjectIdentifier {
    [Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)'] uint64_t toUInt64()
}
template: struct WebCore::PageIdentifierType
class WTF::AtomicObjectIdentifier {
    uint64_t toUInt64()
}
'''
        swift = generate_swift(source)
        self.assertIn('    struct FrameIdentifier: IPCObjectIdentifier {\n', swift)
        self.assertIn('        typealias WebCore_FrameIdentifier = IPCTypes.FrameIdentifier\n', swift)
        self.assertNotIn('PageIdentifier', swift)
        swift_ipc = generate_swift_ipc_types(source)
        self.assertEqual(swift_ipc.count('''struct PageIdentifier: IPCIdentifier {
        let rawValue: UInt64

        init?(rawValue: UInt64) {
            guard rawValue != 0, rawValue != .max else {
                return nil
            }
            self.rawValue = rawValue
        }
    }
'''), 1)
        self.assertEqual(swift_ipc.count('    typealias WebCore_PageIdentifier = IPCWire.Identifier<IPCTypes.PageIdentifier>\n'), 1)
        self.assertNotIn('FrameIdentifier', swift_ipc)

    def test_identifier_condition(self):
        for condition in ('#if ENABLE(A)', '#if ENABLE(A)\n#else'):
            with self.assertRaisesRegex(Exception, r'^\[SwiftIPC\] cannot mark a template: line under a condition: \[SwiftIPC\] template: struct WebCore::TestIdentifierType$'):
                generate_swift_ipc_types(f'''
{condition}
[SwiftIPC] template: struct WebCore::TestIdentifierType
class WTF::ObjectIdentifier {{
    [Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)'] uint64_t toUInt64()
}}
#endif
''')
        self.assertIn('struct TestIdentifier: IPCIdentifier', generate_swift_ipc_types('''
#if ENABLE(A)
#endif
[SwiftIPC] template: struct WebCore::TestIdentifierType
class WTF::ObjectIdentifier {
    [Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)'] uint64_t toUInt64()
}
'''))

    def test_enum_value_assertions(self):
        self.assertEqual(enum_value_assertions('''
[SwiftIPC] enum class WebKit::E : uint16_t {
    A,
    B,
}
'''), [
            'static_assert(sizeof(std::underlying_type_t<WebKit::E>) == sizeof(uint16_t), "IPCTypes.E in GeneratedIPCTypes.swift has the size of the underlying type in .serialization.in");',
            'static_assert(!static_cast<uint16_t>(WebKit::E::A), "IPCTypes.E in GeneratedIPCTypes.swift numbers values in .serialization.in order");',
            'static_assert(static_cast<uint16_t>(WebKit::E::B) == 1, "IPCTypes.E in GeneratedIPCTypes.swift numbers values in .serialization.in order");',
        ])

    def test_identifier_assertions(self):
        sources = [('Shared', read_test_inputs()[1])]
        expected = [
            'static_assert(std::is_same_v<WebCore::TestIdentifier, WTF::ObjectIdentifier<WebCore::TestIdentifierType>>, "IPCTypes.TestIdentifier in GeneratedIPCTypes.swift encodes WebCore::TestIdentifier as the WTF::ObjectIdentifier of its template: line in .serialization.in");',
            'static_assert(std::is_same_v<WebKit::TestAtomicIdentifier, WTF::AtomicObjectIdentifier<WebKit::TestAtomicIdentifierType>>, "IPCTypes.TestAtomicIdentifier in GeneratedIPCTypes.swift encodes WebKit::TestAtomicIdentifier as the WTF::AtomicObjectIdentifier of its template: line in .serialization.in");',
        ]
        serialized_types, _, _ = parse_into_bundles(sources)
        self.assertEqual([line for type in serialized_types for line in generate_serializers.swift_ipc_identifier_assertions(type)], expected)
        _, cpp = generate_into_bundles(sources)
        for bundle in ('Shared', None):
            self.assertEqual([line for line in cpp[bundle].splitlines() if 'in GeneratedIPCTypes.swift encodes' in line], expected)
        self.assertNotIn('in GeneratedIPCTypes.swift encodes', cpp['WebKitPlatform'])

    def test_identifier_assertions_are_in_the_bundle_under_swift_ipc(self):
        _, cpp = generate_into_bundles([('UIProcess', '''
template: struct WebCore::FrameIdentifierType
[SwiftIPC] template: struct WebCore::PageIdentifierType
[WebKitPlatform] class WTF::ObjectIdentifier {
    [Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)'] uint64_t toUInt64()
}
'''), ('Shared', '[SwiftIPC] struct WebKit::S {\n    uint8_t value;\n}\n')])
        assertion = 'static_assert(std::is_same_v<WebCore::PageIdentifier, WTF::ObjectIdentifier<WebCore::PageIdentifierType>>, "IPCTypes.PageIdentifier in GeneratedIPCTypes.swift encodes WebCore::PageIdentifier as the WTF::ObjectIdentifier of its template: line in .serialization.in");'
        for bundle in ('UIProcess', None):
            self.assertEqual(cpp[bundle].count('in GeneratedIPCTypes.swift encodes'), 1)
            self.assertIn(f'\n#if ENABLE(SWIFT_IPC)\n{assertion}\n#endif\n', cpp[bundle])
        for bundle in ('Shared', 'WebKitPlatform'):
            self.assertNotIn('in GeneratedIPCTypes.swift encodes', cpp[bundle])

    def test_members_only_from_the_parent_class(self):
        swift = generate_swift_ipc_types('class WebKit::Base {\n    uint32_t value;\n}\n[SwiftIPC] class WebKit::Derived : WebKit::Base {\n    [NotSerialized] uint32_t m_cache;\n}\n')
        self.assertIn('    struct Derived: Sendable, Equatable {\n        var value: UInt32\n    }\n', swift)
        self.assertIn('            return IPCTypes.Derived(value: value)\n', swift)

    # These state what the bytes depend on, so that a regenerated expected file cannot change it unnoticed. The names are not in sorted order.
    def test_members_are_decoded_and_encoded_in_declaration_order(self):
        swift = generate_swift_ipc_types('[SwiftIPC] struct WebKit::S {\n    uint8_t zulu;\n    uint32_t alpha;\n    uint16_t mike;\n}\n')
        lines = [line.strip() for line in swift.splitlines()]
        self.assertEqual([line for line in lines if line.endswith('.decode(from: &decoder)')], [
            'let zulu = try IPCWire.Scalar<UInt8>.decode(from: &decoder)',
            'let alpha = try IPCWire.Scalar<UInt32>.decode(from: &decoder)',
            'let mike = try IPCWire.Scalar<UInt16>.decode(from: &decoder)',
        ])
        self.assertEqual([line for line in lines if line.endswith(', to: &encoder)')], [
            'IPCWire.Scalar<UInt8>.encode(value.zulu, to: &encoder)',
            'IPCWire.Scalar<UInt32>.encode(value.alpha, to: &encoder)',
            'IPCWire.Scalar<UInt16>.encode(value.mike, to: &encoder)',
        ])

    def test_enum_values_are_numbered_from_zero_and_other_values_fail_to_decode(self):
        swift = generate_swift_ipc_types('[SwiftIPC] enum class WebKit::E : uint16_t {\n    Zulu,\n    Alpha,\n    Mike\n}\n')
        self.assertIn('    enum E: UInt16, Sendable {\n        case zulu = 0\n        case alpha = 1\n        case mike = 2\n    }\n', swift)
        self.assertIn('''            guard let value = IPCTypes.E(rawValue: try IPCWire.Scalar<UInt16>.decode(from: &decoder)) else {
                throw IPCDecodingFailure()
            }
            return value
''', swift)
        self.assertIn('            IPCWire.Scalar<UInt16>.encode(value.rawValue, to: &encoder)\n', swift)

    def test_memberwise_initializers(self):
        self.assertIn('            return IPCTypes.S(first: first, second: second)\n', generate_swift_ipc_types('[SwiftIPC] struct WebKit::S {\n    uint8_t first;\n    uint8_t second;\n}\n'))
        names = [f'{ordinal}MemberWithALongName' for ordinal in ('first', 'second', 'third', 'fourth')]
        swift = generate_swift_ipc_types('[SwiftIPC] struct WebKit::S {\n' + ''.join(f'    uint8_t {name};\n' for name in names) + '}\n')
        self.assertIn('            return IPCTypes.S(\n' + ',\n'.join(f'                {name}: {name}' for name in names) + '\n            )\n', swift)
        for line in swift.splitlines():
            if not line.startswith('//'):
                self.assertLessEqual(len(line), 140, line)


class SwiftIPCErrorTest(unittest.TestCase):
    def assertGenerationFails(self, source, message):
        with self.assertRaisesRegex(Exception, message):
            generate_swift_ipc_types(source)

    def assertBothGenerationsFail(self, source, message):
        self.assertGenerationFails(source, message)
        with self.assertRaisesRegex(Exception, message):
            generate_swift(source)

    def test_option_sets(self):
        self.assertGenerationFails('''
[SwiftIPC, OptionSet] enum class WebKit::E : uint8_t {
    A
}
''', r'\[SwiftIPC\] WebKit::E: enums marked \[SwiftIPC\] do not support the attribute OptionSet yet\.$')

    def test_bool_enums(self):
        for source in ['[SwiftIPC] enum class WebKit::E : bool\n', '[SwiftIPC] enum class WebKit::E : bool {\n    No,\n    Yes\n}\n']:
            self.assertGenerationFails(source, r'\[SwiftIPC\] WebKit::E: bool enums cannot be marked \[SwiftIPC\] yet\.$')

    def test_using_statements(self):
        self.assertGenerationFails('''
[SwiftIPC] using WebKit::V = Variant<uint8_t, uint16_t>
''', r'\[SwiftIPC\] WebKit::V: using statements cannot be marked \[SwiftIPC\] yet\.$')

    def test_ref_counted(self):
        self.assertGenerationFails('''
[SwiftIPC, RefCounted] class WebKit::C {
    uint32_t value;
}
''', r'\[SwiftIPC\] WebKit::C: types marked \[SwiftIPC\] do not support the attribute RefCounted yet\.$')

    def test_aliases(self):
        self.assertGenerationFails('''
[SwiftIPC, Alias=class Pair<float,double>] alias WebCore::FloatPair {
    float first()
}
''', r'\[SwiftIPC\] WebCore::FloatPair: types marked \[SwiftIPC\] do not support the attribute Alias\.$')

    def test_wrapped_cf_types(self):
        self.assertGenerationFails('''
[SwiftIPC] CFFooRef wrapped by WebKit::FooWrapper {
}
''', r'\[SwiftIPC\] CFFooRef: wrapped CF types cannot be marked \[SwiftIPC\]\.$')

    def test_wrapped_objc_types(self):
        self.assertGenerationFails('[SwiftIPC] NSNull wrapped by CoreIPCNull\n', r'^\[SwiftIPC\] is not supported on wrapped types: \[SwiftIPC\] NSNull wrapped by CoreIPCNull$')

    def test_webkit_secure_coding(self):
        self.assertGenerationFails('''
[SwiftIPC] webkit_secure_coding NSSomeFoundationType {
    StringKey: String
}
''', r'\[SwiftIPC\] WebKit::CoreIPCNSSomeFoundationType: webkit_secure_coding types cannot be marked \[SwiftIPC\]\.$')

    def test_subclasses(self):
        self.assertGenerationFails('''
[SwiftIPC] class WebCore::TimingFunction subclasses {
    WebCore::LinearTimingFunction,
}
''', r'\[SwiftIPC\] WebCore::TimingFunction: types serialized as their subclasses cannot be marked \[SwiftIPC\]\.$')

    def test_templates(self):
        self.assertGenerationFails('''
[SwiftIPC] class WebCore::RectEdges<bool> {
    bool top();
}
''', r'\[SwiftIPC\] WebCore::RectEdges<bool>: templates cannot be marked \[SwiftIPC\]\.$')
        self.assertGenerationFails('''
template: class WebKit::Fabulous
[SwiftIPC] class WebKit::TemplateTest {
    bool value;
}
''', r'\[SwiftIPC\] WebKit::TemplateTest: templates cannot be marked \[SwiftIPC\]\.$')
        self.assertGenerationFails('''
[SwiftIPC] template: class WebKit::Fabulous
class WebKit::TemplateTest {
    bool value;
}
''', r'\[SwiftIPC\] WebKit::TemplateTest<WebKit::Fabulous>: only the tag types of WTF::ObjectIdentifier and WTF::AtomicObjectIdentifier can be marked \[SwiftIPC\] on a template: line\.$')

    def test_template_line_attributes(self):
        self.assertGenerationFails('''
[Swift] template: struct WebCore::TestIdentifierType
class WTF::ObjectIdentifier {
    uint64_t toUInt64()
}
''', r'Invalid attribute \(Swift\) found on template: \[Swift\] template: struct WebCore::TestIdentifierType')

    def test_identifiers(self):
        self.assertGenerationFails('''
[SwiftIPC] template: class WebCore::ResourceLoader
class WTF::ObjectIdentifier {
    uint64_t toUInt64()
}
''', r'\[SwiftIPC\] WTF::ObjectIdentifier<WebCore::ResourceLoader>: its tag type must be named like FrameIdentifierType, because the Swift form of the identifier is named after it')
        self.assertGenerationFails('''
[SwiftIPC] template: struct WebCore::NavigationIdentifierType
class WTF::ObjectIdentifier {
    uint64_t toUInt64()
}
[Alias=class ProcessQualified<NavigationIdentifierID>, CustomHeader] alias WebCore::NavigationIdentifier {
    WebCore::NavigationIdentifierID object();
    WebCore::ProcessIdentifier processIdentifier();
};
''', r'\[SwiftIPC\] WTF::ObjectIdentifier<WebCore::NavigationIdentifierType>: WebCore::NavigationIdentifier is described as another type in a .serialization.in file, so it is not this identifier')
        self.assertGenerationFails('''
[SwiftIPC] template: struct WebCore::TestIdentifierType
class WTF::ObjectIdentifier {
    uint32_t toUInt32()
}
''', r'\[SwiftIPC\] WTF::ObjectIdentifier<WebCore::TestIdentifierType>: WTF::ObjectIdentifier must be described as its uint64_t toUInt64\(\), which is how IPCWire.Identifier encodes it')
        validator = "Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)'"
        for member in ['uint64_t toUInt64()', "[Validator='PAL::SessionID::isValidSessionIDValue(*toUInt64)'] uint64_t toUInt64()",
                       "[Validator='WTF::MonotonicObjectIdentifier<WebCore::TestIdentifierType>::isValidIdentifier(*toUInt64)'] uint64_t toUInt64()",
                       f"[{validator}, Validator='*toUInt64 < 100'] uint64_t toUInt64()", f"[{validator}, Precondition='false'] uint64_t toUInt64()"]:
            for identifier in ['ObjectIdentifier', 'AtomicObjectIdentifier']:
                self.assertGenerationFails(f'''
[SwiftIPC] template: struct WebCore::TestIdentifierType
class WTF::{identifier} {{
    {member}
}}
''', rf"\[SwiftIPC\] WTF::{identifier}<WebCore::TestIdentifierType>: WTF::{identifier} must validate its toUInt64\(\) with only \[Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier\(\*toUInt64\)'\], the one check that IPCWire.Identifier makes when it decodes")
        self.assertIn('struct TestIdentifier: IPCIdentifier', generate_swift_ipc_types(_swift_ipc_identifiers))

    def test_create_using(self):
        self.assertGenerationFails('''
[SwiftIPC, CreateUsing=fromValue] struct WebKit::S {
    uint32_t value;
}
''', r'\[SwiftIPC\] WebKit::S: types marked \[SwiftIPC\] do not support the attribute CreateUsing, because Swift would not make the checks that the C\+\+ function may make')

    def test_create_using_on_a_parent_class(self):
        # The C++ decoder of a derived type constructs each parent with the parent's CreateUsing function.
        base = '[CreateUsing=fromValue] class WebKit::Base {\n    uint32_t value;\n}\n'
        middle = 'class WebKit::Middle : WebKit::Base {\n    uint8_t other;\n}\n'
        for parents, parent in ((base, 'Base'), (base + middle, 'Middle')):
            self.assertGenerationFails(
                parents + f'[SwiftIPC] class WebKit::S : WebKit::{parent} {{\n    uint8_t flag;\n}}\n',
                r'\[SwiftIPC\] WebKit::S: its parent class WebKit::Base has the attribute CreateUsing, and Swift would not make the checks that the C\+\+ function may make\.$')

    def test_other_type_attributes(self):
        self.assertGenerationFails('''
[SwiftIPC, CustomEncoder] struct WebKit::S {
    uint32_t value;
}
''', r'\[SwiftIPC\] WebKit::S: types marked \[SwiftIPC\] do not support the attribute CustomEncoder\.$')
        self.assertGenerationFails('''
[SwiftIPC, Unknown] enum class WebKit::E : uint8_t {
    A
}
''', r'\[SwiftIPC\] WebKit::E: enums marked \[SwiftIPC\] do not support the attribute Unknown\.$')

    def test_types_without_namespace(self):
        self.assertGenerationFails('''
[SwiftIPC] struct S {
    uint32_t value;
}
''', r'\[SwiftIPC\] S: types marked \[SwiftIPC\] must be in a namespace, because Swift IPC names their coders by qualified C\+\+ name')
        self.assertGenerationFails('''
[SwiftIPC] enum class E : uint8_t {
    A
}
''', r'\[SwiftIPC\] E: types marked \[SwiftIPC\] must be in a namespace')

    def test_conditional_members(self):
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::S {
    uint32_t a;
#if ENABLE(B)
    uint32_t b;
#endif
}
''', r'\[SwiftIPC\] WebKit::S: member b: types marked \[SwiftIPC\] cannot have conditional members, because Swift does not see every macro that C\+\+ does')
        swift = generate_swift_ipc_types('''
[SwiftIPC] struct WebKit::S {
    uint32_t value;
#if ENABLE(A)
    [NotSerialized] uint32_t cache;
#endif
}
''')
        self.assertIn('    struct S: Sendable, Equatable {\n        var value: UInt32\n    }\n', swift)

    def test_conditional_enum_values(self):
        self.assertGenerationFails('''
[SwiftIPC] enum class WebKit::E : uint8_t {
    A,
#if ENABLE(B)
    B,
#endif
}
''', r'\[SwiftIPC\] WebKit::E: value B: enums marked \[SwiftIPC\] cannot have conditional values, because Swift does not see every macro that C\+\+ does')

    def test_unsupported_member_attributes(self):
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::S {
    [Validator='value > 1'] uint32_t value;
}
''', r'\[SwiftIPC\] WebKit::S: member value: types marked \[SwiftIPC\] do not support the member attribute Validator')
        self.assertGenerationFails('''
class WebKit::Base {
    [Validator='value > 1'] uint32_t value;
}
[SwiftIPC] class WebKit::Derived : WebKit::Base {
    uint32_t otherValue;
}
''', r'\[SwiftIPC\] WebKit::Derived: member value: types marked \[SwiftIPC\] do not support the member attribute Validator')

    def test_parent_class(self):
        self.assertGenerationFails('''
[SwiftIPC] class WebKit::Derived : WebKit::Unknown {
    uint32_t value;
}
''', r'\[SwiftIPC\] WebKit::Derived: its parent class WebKit::Unknown is not described in a .serialization.in file, so it has no Swift form')

    def test_nothing_to_serialize(self):
        message = r'^\[SwiftIPC\] WebKit::S: types marked \[SwiftIPC\] must serialize at least one member, because a vector checks its element count against the bytes left, so each element must take at least one byte\.$'
        self.assertGenerationFails('[SwiftIPC] struct WebKit::S {\n}\n', message)
        self.assertGenerationFails('[SwiftIPC] struct WebKit::S {\n    [NotSerialized] uint32_t m_cache;\n    [NotSerialized] bool m_dirty;\n}\n', message)
        self.assertGenerationFails('class WebKit::Base {\n}\n[SwiftIPC] class WebKit::S : WebKit::Base {\n}\n', message)
        self.assertGenerationFails('class WebKit::Base {\n    [NotSerialized] uint32_t m_cache;\n}\n[SwiftIPC] class WebKit::S : WebKit::Base {\n}\n', message)

    def test_described_more_than_once(self):
        self.assertBothGenerationsFail('''
#if ENABLE(A)
[SwiftIPC] struct WebKit::S {
    uint32_t value;
}
#else
struct WebKit::S {
    uint64_t value;
}
#endif
''', r'WebKit::S cannot be marked \[SwiftIPC\] and be described more than once, because Swift does not see every macro that C\+\+ does')

    def test_unsupported_member_names(self):
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::S {
    uint32_t functionCall().member;
}
''', r'\[SwiftIPC\] WebKit::S: member functionCall\(\).member: types marked \[SwiftIPC\] can only have members that are variables or member functions without arguments')
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::S {
    uint32_t m_value;
    uint32_t value();
}
''', r'\[SwiftIPC\] WebKit::S: more than one of its members would be named value in Swift')

    def test_disallowed_names(self):
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::S {
    uint32_t m_Type;
}
''', r'\[SwiftIPC\] WebKit::S: member m_Type: it would be named Type in Swift, which cannot be the name of a property')
        self.assertBothGenerationsFail('''
[SwiftIPC, Nested] enum class WebCore::PlatformEvent::Type : uint8_t {
    Value
}
''', r'WebCore::PlatformEvent::Type cannot have a Swift form, because Swift does not allow a type named Type')
        self.assertBothGenerationsFail('''
[SwiftIPC] struct WebKit::IPCIdentifier {
    uint32_t value;
}
''', r'WebKit::IPCIdentifier cannot have a Swift form, because IPCTypes\.IPCIdentifier would hide the Swift type IPCIdentifier')
        # IPCTypes.WTF would hide the namespace of WTF.String from every Swift IPC form, whichever attribute declares it.
        for attribute in ('SwiftIPC', 'Swift'):
            self.assertBothGenerationsFail(f'''
[{attribute}] struct WebKit::WTF {{
    uint32_t value;
}}
''', r'WebKit::WTF cannot have a Swift form, because IPCTypes\.WTF would hide the Swift type WTF')

    def test_names_the_decoding_function_uses(self):
        for name, swift_name, hidden in [('m_decoder', 'decoder', "the decoding function's parameter"), ('IPCWire()', 'IPCWire', 'the namespace IPCWire')]:
            self.assertGenerationFails(f'''
[SwiftIPC] struct WebKit::S {{
    uint32_t {name};
}}
''', rf'\[SwiftIPC\] WebKit::S: member {re.escape(name)}: it would be named {swift_name} in Swift, which would hide {hidden} in its decoding function')
        # The decoding function does not write WTF, and a property does not hide the namespace where a type is expected.
        self.assertIn('        var WTF: UInt32\n        var text: WTF.String\n', generate_swift_ipc_types('[SwiftIPC] struct WebKit::S {\n    uint32_t WTF;\n    String text;\n}\n'))

    def test_marked_swift_and_swift_ipc(self):
        self.assertBothGenerationsFail('''
[Swift, SwiftIPC] struct WebKit::S {
    uint32_t value;
}
''', r'WebKit::S cannot be marked both \[Swift\] and \[SwiftIPC\], because each would give it a different Swift form named IPCTypes\.S')
        self.assertBothGenerationsFail('''
[Swift, SwiftIPC] enum class WebKit::E : uint8_t {
    A
}
''', r'WebKit::E cannot be marked both \[Swift\] and \[SwiftIPC\]')

    def test_name_collisions(self):
        self.assertBothGenerationsFail('''
[Swift] struct WebKit::Thing {
    uint32_t value;
}
[SwiftIPC] enum class WebCore::Thing : uint8_t {
    Value
}
''', r'WebCore::Thing and WebKit::Thing would both be IPCTypes\.Thing in Swift')
        self.assertBothGenerationsFail(_swift_ipc_identifiers + '''
[SwiftIPC] struct WebKit::TestIdentifier {
    uint32_t value;
}
''', r'WebCore::TestIdentifier and WebKit::TestIdentifier would both be IPCTypes\.TestIdentifier in Swift')
        self.assertBothGenerationsFail(_identifiers + '''
[SwiftIPC] struct WebKit::FrameIdentifier {
    uint32_t value;
}
''', r'WebCore::FrameIdentifier and WebKit::FrameIdentifier would both be IPCTypes\.FrameIdentifier in Swift')

    def test_underscores(self):
        def message(cpp_name, cxx_name):
            return rf"Swift IPC does not support '{cpp_name}', because with an underscore in its qualified C\+\+ name, its name in IPCWire\.CxxName, {cxx_name}, could also be another type's"
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::Inner_Thing {
    uint32_t value;
}
[SwiftIPC] struct WebKit_Inner::Thing {
    uint32_t value;
}
''', r'\[SwiftIPC\] WebKit::Inner_Thing: ' + message('WebKit::Inner_Thing', 'WebKit_Inner_Thing'))
        self.assertGenerationFails('[SwiftIPC] struct WebKit_Inner::Thing {\n    uint32_t value;\n}\n', r'\[SwiftIPC\] WebKit_Inner::Thing: ' + message('WebKit_Inner::Thing', 'WebKit_Inner_Thing'))
        self.assertGenerationFails('[SwiftIPC] class WebKit::_Thing {\n    uint32_t value;\n}\n', r'\[SwiftIPC\] WebKit::_Thing: ' + message('WebKit::_Thing', 'WebKit__Thing'))
        self.assertGenerationFails('[SwiftIPC] enum class WebKit::Inner_Kind : uint8_t {\n    Value\n}\n', r'\[SwiftIPC\] WebKit::Inner_Kind: ' + message('WebKit::Inner_Kind', 'WebKit_Inner_Kind'))
        self.assertGenerationFails(_swift_ipc_identifiers.replace('WebCore::TestIdentifierType', 'WebCore::Test_IdentifierType'),
                                   r'\[SwiftIPC\] WTF::ObjectIdentifier<WebCore::Test_IdentifierType>: ' + message('WebCore::Test_Identifier', 'WebCore_Test_Identifier'))
        self.assertGenerationFails('''
[SwiftIPC] enum class WebKit::Inner_Kind : uint8_t {
    Value
}
[SwiftIPC] struct WebKit::S {
    WebKit::Inner_Kind kind;
}
''', r'\[SwiftIPC\] WebKit::Inner_Kind: ' + message('WebKit::Inner_Kind', 'WebKit_Inner_Kind'))
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::S {
    Vector<WebKit::Inner_Kind> kinds;
}
''', r'\[SwiftIPC\] WebKit::S: member kinds: ' + message('WebKit::Inner_Kind', 'WebKit_Inner_Kind'))
        swift = generate_swift('[Swift] struct WebKit::Inner_Thing {\n    uint32_t value;\n}\n')
        self.assertIn('        typealias WebKit_Inner_Thing = IPCTypes.Inner_Thing\n', swift)

    def test_member_types_without_swift_ipc_form(self):
        for description in ['struct WebKit::Other {\n    uint32_t value;\n}\n', '[Swift] struct WebKit::Other {\n    uint32_t value;\n}\n',
                            'template: struct WebKit::OtherType\nclass WTF::ObjectIdentifier {\n    uint64_t toUInt64()\n}\n']:
            self.assertGenerationFails(description + '''
[SwiftIPC] struct WebKit::S {
    Vector<std::optional<WebKit::Other>> values;
}
''', r'\[SwiftIPC\] WebKit::S: member values: WebKit::Other has no Swift IPC form. It must be marked \[SwiftIPC\] in a .serialization.in file')

    def test_member_type_in_another_namespace(self):
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::Inner {
    uint32_t value;
}
[SwiftIPC] struct WebKit::S {
    std::optional<WebCore::Inner> inner;
}
''', r'\[SwiftIPC\] WebKit::S: member inner: WebCore::Inner would be IPCTypes\.Inner in Swift, which is the Swift form of WebKit::Inner')

    def test_unmappable_member_types(self):
        self.assertGenerationFails('''
[SwiftIPC] struct WebKit::S {
    int value;
}
''', r"\[SwiftIPC\] WebKit::S: member value: Swift IPC messages cannot take 'int'")

    def test_enums(self):
        self.assertGenerationFails('[SwiftIPC] enum class WebKit::E : uint8_t {\n}\n', r'\[SwiftIPC\] WebKit::E: an enum marked \[SwiftIPC\] must list its values')
        self.assertGenerationFails('''
[SwiftIPC] enum class WebKit::E : double {
    A
}
''', r'\[SwiftIPC\] WebKit::E: the underlying type of an enum marked \[SwiftIPC\] must be an integer type')
        self.assertGenerationFails('''
[SwiftIPC] enum class WebKit::E : int {
    A
}
''', r"\[SwiftIPC\] WebKit::E: Swift IPC messages cannot take 'int'")
        self.assertGenerationFails('''
[SwiftIPC] enum class WebKit::E : uint8_t {
    URL,
    Url
}
''', r'\[SwiftIPC\] WebKit::E: more than one of its values would be named url in Swift')
        self.assertGenerationFails('''
[SwiftIPC] enum class WebKit::E : uint8_t {
    RawValue
}
''', r'\[SwiftIPC\] WebKit::E: a value would be named rawValue in Swift')

    def test_conditions(self):
        self.assertGenerationFails('''
#if OS(WINDOWS)
[SwiftIPC] struct WebKit::S {
    uint32_t value;
}
#endif
''', r"\[SwiftIPC\] WebKit::S: 'OS\(WINDOWS\)' cannot be evaluated in Swift")


class ConstMemberTest(unittest.TestCase):
    def decode(self, source):
        serialized_types, _, _, _, _, _ = generate_serializers.parse_serialized_types(source.splitlines())
        serialized_types = generate_serializers.resolve_inheritance(serialized_types)
        type = serialized_types[0]
        return generate_serializers.decode_type(type, serialized_types) + generate_serializers.construct_type(type, None, 0)

    def test_const_member(self):
        lines = self.decode('''
[RefCounted] class WebKit::C {
    [Const] Vector<int> values;
    Vector<int> others;
}
''')
        self.assertIn('    const auto values = decoder.decode<Vector<int>>();', lines)
        self.assertIn('    auto others = decoder.decode<Vector<int>>();', lines)
        self.assertIn('    *values,', lines)
        self.assertIn('    WTF::move(*others)', lines)

    def test_unsupported_combinations(self):
        for source in ['''
class WebKit::C {
    [Const, EncodeRequestBody] WebCore::ResourceRequest request;
}
''', '''
class WebKit::C {
    [OptionalTupleBits] OptionSet<WebKit::Bits> bits;
    [Const, OptionalTupleBit=WebKit::Bits::Value] Vector<int> values;
}
''']:
            with self.assertRaisesRegex(Exception, r'WebKit::C: member \w+: Const is not supported together with OptionalTupleBits, OptionalTupleBit, or EncodeRequestBody'):
                self.decode(source)
        with self.assertRaisesRegex(Exception, r'WebKit::C: member values: Const is not supported on types with LegacyPopulateFromEmptyConstructor'):
            self.decode('''
[LegacyPopulateFromEmptyConstructor] class WebKit::C {
    [Const] Vector<int> values;
}
''')


class WebKitSharedExportTest(unittest.TestCase):
    def parse(self, source, bundle):
        serialized_types, serialized_enums, headers, _, _, objc_wrapped_types = generate_serializers.parse_serialized_types(source.splitlines())
        serialized_types = generate_serializers.resolve_inheritance(serialized_types)
        for item in serialized_types + serialized_enums:
            item.bundle = bundle
        return serialized_types, serialized_enums, headers, objc_wrapped_types

    def generate(self, bundle):
        serialized_types, serialized_enums, headers, objc_wrapped_types = self.parse('''
struct WebKit::S {
    int value;
}
[Nested] struct WebKit::N {
    int value;
}
enum class WebKit::E : uint8_t {
    A
}
enum class WebKit::B : bool
[Nested] enum class WebKit::M : uint8_t {
    A
}
''', bundle)
        header = generate_serializers.generate_header(serialized_types, serialized_enums, [])
        impl = generate_serializers.generate_impl(serialized_types, serialized_enums, headers, False, objc_wrapped_types, bundle)
        return header.splitlines() + impl.splitlines()

    def test_bundles_built_with_shared_and_platform(self):
        for bundle in ['Shared', 'SharedExtensions', 'Platform', 'Common']:
            with self.subTest(bundle=bundle):
                lines = self.generate(bundle)
                self.assertIn('template<> struct WEBKIT_SHARED_EXPORT ArgumentCoder<WebKit::S> {', lines)
                self.assertIn('template<> WEBKIT_SHARED_EXPORT bool isValidEnum<WebKit::E>(uint8_t);', lines)
                for name in ['E', 'B', 'M']:
                    self.assertIn(f'template<> WEBKIT_SHARED_EXPORT bool isValidEnum<WebKit::{name}>(uint8_t value)', lines)
                self.assertIn('template<> struct ArgumentCoder<WebKit::N> {', lines)

    def test_other_bundles(self):
        for bundle in ['UIProcess', 'WebProcess', 'GPUProcess', 'NetworkProcess', 'ModelProcess']:
            with self.subTest(bundle=bundle):
                lines = self.generate(bundle)
                self.assertIn('template<> struct ArgumentCoder<WebKit::S> {', lines)
                self.assertEqual([line for line in lines if 'WEBKIT_SHARED_EXPORT' in line], [])

    def test_webkit_platform(self):
        serialized_types, serialized_enums, _, _ = self.parse('''
[WebKitPlatform] struct WebKit::S {
    int value;
}
[WebKitPlatform] enum class WebKit::E : uint8_t {
    A
}
''', 'UIProcess')
        self.assertEqual(generate_serializers.webkit_shared_export(serialized_types[0]), 'WEBKIT_SHARED_EXPORT ')
        self.assertEqual(generate_serializers.webkit_shared_export(serialized_enums[0]), 'WEBKIT_SHARED_EXPORT ')


class ImportedModulesTest(unittest.TestCase):
    def test_imports_only_modules_the_build_lists(self):
        # DerivedSources.make and CMakeLists.txt rerun generate-serializers.py when these change, and no other modules of webkit/.
        listed_modules = {'webkit', 'webkit.opaque_ipc_types', 'webkit.output', 'webkit.swift_types'}
        with tempfile.TemporaryDirectory() as output_directory:
            arguments = [os.path.join(scripts_directory, 'generate-serializers.py'), 'cpp', '--output-dir', output_directory]
            arguments += [os.path.join(tests_directory, name) for name in ('TestSerializedType.serialization.in', 'TestSwiftIPCTypes.serialization.in')]
            result = subprocess.run([sys.executable, '-X', 'importtime'] + arguments, cwd=output_directory, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        imported_modules = {line.split('|')[-1].strip() for line in result.stderr.splitlines() if line.startswith('import time:')}
        self.assertIn('webkit.swift_types', imported_modules)
        self.assertLessEqual({name for name in imported_modules if name.split('.')[0] == 'webkit'}, listed_modules)


if __name__ == '__main__':
    unittest.main()
