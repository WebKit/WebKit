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

"""The Swift form of IPC types, for Swift receivers of messages that take Swift types.

A C++ type in a .messages.in or .serialization.in file maps to two Swift spellings: the
type a Swift handler sees, and the IPCCoder (SwiftCoding.swift) that decodes and encodes
it in the same wire format as the C++ ArgumentCoder. Types described by .serialization.in
and marked [Swift] are generated into the IPCTypes namespace, and are their own coders.
IPCTypes.CxxName gives each of them a second name made from its qualified C++ name, which
generated message receivers spell coders with, so that a message naming a C++ type that has
no Swift form does not compile, even if another C++ type with the same unqualified name has one.

Receivers marked Swift=FLAG or SwiftMessages use swift_ipc_type_and_coder instead, whose coders
are in the IPCWire namespace of the Swift IPC runtime. It spells the coder of a type in IPCTypes
as IPCWire.CxxName.NS_T, for the same reason, and supports fewer C++ templates. Both generators
spell names in Swift IPC files with swift_ipc_name, and put those files, with the imports of
swift_ipc_import_lines, inside SWIFT_IPC_FILE_CONDITIONS.
"""

import re

SWIFT_TYPES_NAMESPACE = 'IPCTypes'
SWIFT_CXX_NAMES = 'CxxName'
SWIFT_IPC_CODERS_NAMESPACE = 'IPCWire'
SWIFT_IPC_FILE_CONDITIONS = ('compiler(>=6.5)', 'ENABLE_SWIFT_IPC')

# The lineLength of the repository's .swift-format, which the style checker holds the Swift baselines to.
SWIFT_LINE_LENGTH = 140
_SWIFT_INDENTATION = '    '

_PRIMITIVE_TYPES = {
    'bool': 'Bool',
    'uint8_t': 'UInt8',
    'uint16_t': 'UInt16',
    'uint32_t': 'UInt32',
    'uint64_t': 'UInt64',
    'int8_t': 'Int8',
    'int16_t': 'Int16',
    'int32_t': 'Int32',
    'int64_t': 'Int64',
    'float': 'Float',
    'double': 'Double',
}

# Wire-compatible C++ templates of one type argument: (Swift value type format, coder format).
_SINGLE_ARGUMENT_TEMPLATES = {
    'Vector': ('[%s]', 'IPCCoding.Vector<%s>'),
    'std::optional': ('%s?', 'IPCCoding.StdOptional<%s>'),
    'Markable': ('%s?', 'IPCCoding.Markable<%s>'),
    # A RefPtr is encoded as a std::optional of its pointee.
    'RefPtr': ('%s?', 'IPCCoding.StdOptional<%s>'),
}

# Ref<T> is encoded as T, and OptionSet<E> is the Swift OptionSet generated for E.
_TRANSPARENT_TEMPLATES = ('Ref', 'OptionSet')


class UnmappableSwiftType(Exception):
    pass


class UnmappableSwiftCondition(Exception):
    pass


def strip_cpp_type_decorations(cpp_type):
    return re.sub(r'^(?:const\s+|struct\s+|class\s+|enum\s+)+', '', cpp_type.strip()).rstrip('&').strip()


def split_template_arguments(arguments):
    result = []
    depth = 0
    current = ''
    for character in arguments:
        if character == '<':
            depth += 1
        elif character == '>':
            depth -= 1
        if character == ',' and not depth:
            result.append(current.strip())
            current = ''
            continue
        current += character
    result.append(current.strip())
    return result


def swift_cxx_name(cpp_name):
    """The name in IPCTypes.CxxName of the Swift form of a qualified C++ type, like WebCore_FrameIdentifier."""
    return cpp_name.removeprefix('::').replace('::', '_')


def swift_type_and_coder(cpp_type, cxx_name_coders=True):
    """Returns (Swift value type, Swift IPCCoder type) for a C++ IPC type, or raises UnmappableSwiftType.

    With cxx_name_coders, the coder of a type in IPCTypes is spelled by its C++ name, as IPCTypes.CxxName.NS_T."""
    cpp_type = strip_cpp_type_decorations(cpp_type)

    if cpp_type in _PRIMITIVE_TYPES:
        swift_type = _PRIMITIVE_TYPES[cpp_type]
        return (swift_type, swift_type)

    if cpp_type in ('String', 'WTF::String'):
        return ('String?', 'IPCCoding.WTFString')

    match = re.match(r'^([A-Za-z_][A-Za-z_0-9:]*)<(.+)>$', cpp_type)
    if match:
        template, arguments = match.group(1), split_template_arguments(match.group(2))
        template = re.sub(r'^WTF::', '', template)
        if template in _SINGLE_ARGUMENT_TEMPLATES and (len(arguments) == 1 or template == 'Markable'):
            value_format, coder_format = _SINGLE_ARGUMENT_TEMPLATES[template]
            inner_type, inner_coder = swift_type_and_coder(arguments[0], cxx_name_coders)
            return (value_format % inner_type, coder_format % inner_coder)
        if template in _TRANSPARENT_TEMPLATES and len(arguments) == 1:
            return swift_type_and_coder(arguments[0], cxx_name_coders)
        raise UnmappableSwiftType("'%s' has no Swift form: %s<> is not supported in messages that take Swift types." % (cpp_type, template))

    # A leading :: qualifies a name from the global namespace, as .messages.in and .serialization.in files write the
    # types of namespaces that WebKit also has, like ::WebGPU.
    qualified_type = cpp_type.removeprefix('::')
    match = re.match(r'^(?:[A-Za-z_][A-Za-z_0-9]*::)+([A-Za-z_][A-Za-z_0-9]*)$', qualified_type)
    if match and not qualified_type.startswith('WTF::') and not qualified_type.startswith('std::'):
        swift_type = '%s.%s' % (SWIFT_TYPES_NAMESPACE, match.group(1))
        if not cxx_name_coders:
            return (swift_type, swift_type)
        return (swift_type, '%s.%s.%s' % (SWIFT_TYPES_NAMESPACE, SWIFT_CXX_NAMES, swift_cxx_name(cpp_type)))

    raise UnmappableSwiftType("'%s' has no Swift form. Messages that take Swift types support integers, bool, float, "
                              "double, String, Vector, std::optional, Markable, Ref, RefPtr, OptionSet and types "
                              "marked [Swift] in a .serialization.in file." % cpp_type)


def swift_coder(cpp_type):
    return swift_type_and_coder(cpp_type)[1]


_SWIFT_IPC_PRIMITIVE_TYPES = {
    'bool': ('Bool', 'IPCWire.Boolean'),
    'uint8_t': ('UInt8', 'IPCWire.Scalar<UInt8>'),
    'uint16_t': ('UInt16', 'IPCWire.Scalar<UInt16>'),
    'uint32_t': ('UInt32', 'IPCWire.Scalar<UInt32>'),
    'uint64_t': ('UInt64', 'IPCWire.Scalar<UInt64>'),
    'int8_t': ('Int8', 'IPCWire.Scalar<Int8>'),
    'int16_t': ('Int16', 'IPCWire.Scalar<Int16>'),
    'int32_t': ('Int32', 'IPCWire.Scalar<Int32>'),
    'int64_t': ('Int64', 'IPCWire.Scalar<Int64>'),
    # C++ encodes size_t at its own width, which is UInt's.
    'size_t': ('UInt', 'IPCWire.Scalar<UInt>'),
    'float': ('Float', 'IPCWire.FloatingPoint<Float>'),
    'double': ('Double', 'IPCWire.FloatingPoint<Double>'),
}

# The C++ namespace WTF as Swift imports it, and the Swift module that has it.
SWIFT_WTF_NAMESPACE = 'WTF'
SWIFT_WTF_MODULE = 'wtf'

# WTF::String itself, not Swift's String: the null string is a state of the value, so it needs no optional of its own.
_SWIFT_IPC_STRING = ('%s.String' % SWIFT_WTF_NAMESPACE, 'IPCWire.WTFString')

# The Swift standard library types that swift_ipc_type_and_coder writes. String is not one: with wtf imported, a bare String is WTF::String.
SWIFT_IPC_STANDARD_TYPE_NAMES = frozenset(swift_type for swift_type, _ in _SWIFT_IPC_PRIMITIVE_TYPES.values())

_SWIFT_IPC_SINGLE_ARGUMENT_TEMPLATES = {
    'Vector': ('[%s]', 'IPCWire.Vector<%s>'),
    'std::optional': ('%s?', 'IPCWire.StdOptional<%s>'),
}

_SWIFT_IPC_SUPPORTED_TYPES = ('bool, fixed-width integers, size_t, float, double, String, Vector<T>, std::optional<T> and '
                              'namespace-qualified types outside WTF and std that have a Swift form')


def _unmappable_swift_ipc_type(cpp_type):
    return UnmappableSwiftType("Swift IPC messages cannot take '%s'; they take only %s." % (cpp_type, _SWIFT_IPC_SUPPORTED_TYPES))


def swift_ipc_cxx_name(cpp_name):
    """The name in IPCWire.CxxName of a qualified C++ type, or raises UnmappableSwiftType if another C++ type could have it too."""
    if '_' in cpp_name:
        raise UnmappableSwiftType("Swift IPC does not support '%s', because with an underscore in its qualified C++ name, its name in %s.%s, %s, could also be another type's."
                                  % (cpp_name, SWIFT_IPC_CODERS_NAMESPACE, SWIFT_CXX_NAMES, swift_cxx_name(cpp_name)))
    return swift_cxx_name(cpp_name)


def swift_ipc_type_and_coder(cpp_type):
    """Returns (Swift value type, IPCWire coder type) for a C++ argument of a Swift IPC message, or raises UnmappableSwiftType."""
    cpp_type = strip_cpp_type_decorations(cpp_type)

    if cpp_type in _SWIFT_IPC_PRIMITIVE_TYPES:
        return _SWIFT_IPC_PRIMITIVE_TYPES[cpp_type]

    if cpp_type in ('String', 'WTF::String'):
        return _SWIFT_IPC_STRING

    match = re.match(r'^([A-Za-z_][A-Za-z_0-9:]*)<(.+)>$', cpp_type)
    if match:
        template, arguments = re.sub(r'^WTF::', '', match.group(1)), split_template_arguments(match.group(2))
        if template in _SWIFT_IPC_SINGLE_ARGUMENT_TEMPLATES and len(arguments) == 1:
            value_format, coder_format = _SWIFT_IPC_SINGLE_ARGUMENT_TEMPLATES[template]
            inner_type, inner_coder = swift_ipc_type_and_coder(arguments[0])
            return (value_format % inner_type, coder_format % inner_coder)
        if template == 'std::span':
            raise UnmappableSwiftType("Swift IPC messages cannot take '%s' yet, because std::span is not supported; they take only %s." % (cpp_type, _SWIFT_IPC_SUPPORTED_TYPES))
        raise _unmappable_swift_ipc_type(cpp_type)

    qualified_type = cpp_type.removeprefix('::')
    match = re.match(r'^(?:[A-Za-z_][A-Za-z_0-9]*::)+([A-Za-z_][A-Za-z_0-9]*)$', qualified_type)
    if match and not qualified_type.startswith('WTF::') and not qualified_type.startswith('std::'):
        return ('%s.%s' % (SWIFT_TYPES_NAMESPACE, match.group(1)), '%s.%s.%s' % (SWIFT_IPC_CODERS_NAMESPACE, SWIFT_CXX_NAMES, swift_ipc_cxx_name(cpp_type)))

    raise _unmappable_swift_ipc_type(cpp_type)


def swift_ipc_import_lines(lines):
    """The imports that the lines of a Swift IPC file need: the module of WTF.String, if code names it. Comments do not count."""
    string_type = re.compile(r'(?<![\w.])%s\b' % re.escape(_SWIFT_IPC_STRING[0]))
    if any(string_type.search(line.split('//')[0]) for line in lines):
        return ['import %s' % SWIFT_WTF_MODULE]
    return []


# The keywords of The Swift Programming Language ("Lexical Structure"), including those reserved only in some contexts.
_SWIFT_KEYWORDS = frozenset([
    'associatedtype', 'borrowing', 'class', 'consuming', 'deinit', 'enum', 'extension', 'fileprivate', 'func', 'import', 'init', 'inout',
    'internal', 'let', 'nonisolated', 'open', 'operator', 'private', 'precedencegroup', 'protocol', 'public', 'rethrows', 'static', 'struct',
    'subscript', 'typealias', 'var',
    'break', 'case', 'catch', 'continue', 'default', 'defer', 'do', 'else', 'fallthrough', 'for', 'guard', 'if', 'in', 'repeat', 'return',
    'throw', 'switch', 'where', 'while',
    'Any', 'as', 'await', 'false', 'is', 'nil', 'self', 'Self', 'super', 'throws', 'true', 'try',
    'associativity', 'async', 'convenience', 'didSet', 'dynamic', 'final', 'get', 'indirect', 'infix', 'lazy', 'left', 'mutating', 'none',
    'nonmutating', 'optional', 'override', 'package', 'postfix', 'precedence', 'prefix', 'Protocol', 'required', 'right', 'set', 'some', 'Type',
    'unowned', 'weak', 'willSet',
])


def swift_ipc_name(name, as_label=False):
    """A name as Swift IPC code writes it. Argument and tuple element labels can be any keyword except inout, and
    the compiler warns about backticks it does not need there."""
    if name in _SWIFT_KEYWORDS and (not as_label or name == 'inout'):
        return '`%s`' % name
    return name


def swift_wrapped_list(indentation, prefix, elements, suffix=''):
    """The lines of prefix(elements)suffix: one line if it fits SWIFT_LINE_LENGTH, else one element per line, as swift-format leaves it."""
    line = '%s%s(%s)%s' % (indentation, prefix, ', '.join(elements), suffix)
    if not elements or len(line) <= SWIFT_LINE_LENGTH:
        return [line]
    element_indentation = indentation + _SWIFT_INDENTATION
    return (['%s%s(' % (indentation, prefix)]
            + ['%s%s,' % (element_indentation, element) for element in elements[:-1]]
            + ['%s%s' % (element_indentation, elements[-1]), '%s)%s' % (indentation, suffix)])


_SWIFT_CONDITION_MACROS = {
    'ENABLE': 'ENABLE_%s',
    'HAVE': 'HAVE_%s',
    'USE': 'USE_%s',
    'PLATFORM': 'WTF_PLATFORM_%s',
}

_SWIFT_CONDITION_MACRO_PREFIXES = ('ENABLE_', 'HAVE_', 'USE_', 'WTF_PLATFORM_', 'ASSERT_')


def swift_condition(cpp_condition):
    """Translates a preprocessor condition to a Swift #if condition, or raises UnmappableSwiftCondition.

    Swift sees only some of the HAVE_/USE_/ENABLE_/WTF_PLATFORM_/ASSERT_ macros that are true for C++
    (generate-platform-args), and nothing else, so a condition can differ between Swift and C++. Use it only where
    that difference fails to build or Swift rejects the message, never to choose how bytes are decoded."""
    def replace(match):
        macro, argument = match.group(1), match.group(2)
        if macro not in _SWIFT_CONDITION_MACROS:
            raise UnmappableSwiftCondition("'%s' cannot be evaluated in Swift: %s() is not available there." % (cpp_condition, macro))
        return _SWIFT_CONDITION_MACROS[macro] % argument

    result = re.sub(r'\b([A-Za-z_][A-Za-z_0-9]*)\(\s*([A-Za-z_0-9]+)\s*\)', replace, cpp_condition)
    if re.search(r'[A-Za-z_0-9]\s*\(', result):
        raise UnmappableSwiftCondition("'%s' cannot be evaluated in Swift." % cpp_condition)
    for token in re.findall(r'[A-Za-z_0-9]+|&&|\|\||[^\s]', result):
        if re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*', token):
            if not token.startswith(_SWIFT_CONDITION_MACRO_PREFIXES):
                raise UnmappableSwiftCondition("'%s' cannot be evaluated in Swift: %s is not available there." % (cpp_condition, token))
        elif token not in ('!', '&&', '||', '(', ')'):
            raise UnmappableSwiftCondition("'%s' cannot be evaluated in Swift." % cpp_condition)
    return result
