#!/usr/bin/env python3
#
# Copyright (C) 2022-2024 Apple Inc. All rights reserved.
# Copyright (C) 2024 Sony Interactive Entertainment Inc.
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

import argparse
import copy
import os
import re
import sys

from webkit import swift_types
from webkit.opaque_ipc_types import OPAQUE_TYPES, is_opaque_type, opaque_ipc_types
from webkit.output import write_output

# Generated serializers are split into per-bundle translation units to keep
# any single .{mm,cpp} from dominating the critical path. Each
# .serialization.in input is matched against this prefix list and routed to
# the bundle with the longest matching prefix; the bundle name is the prefix
# with path separators stripped (e.g. 'Shared/WebGPU' -> 'SharedWebGPU').
#
# The match key is the input file's path relative to the repo root, with the
# '.serialization.in' suffix stripped, so a directory entry like 'Shared'
# captures everything under Shared/, and a file-level entry like
# 'Shared/WebCoreArgumentCodersMedia' captures just that one file (because
# 'Shared/WebCoreArgumentCodersMedia' is a longer match than 'Shared').
#
# Anything not matching any prefix lands in the 'Common' bundle. The Common
# bundle is always emitted (even when empty) so build-system file lists stay
# stable.
BUNDLE_PREFIXES = [
    'Shared',
    'Shared/Extensions',
    'Shared/WebGPU',
    'Shared/WebCoreArgumentCodersAuth',
    'Shared/WebCoreArgumentCodersMedia',
    'Shared/WebCoreArgumentCodersNetwork',
    'Shared/WebCoreArgumentCodersPayment',
    'Shared/WebCoreArgumentCodersStorage',
    'WebProcess',
    'GPUProcess',
    'NetworkProcess',
    'Platform',
    'ModelProcess',
    'UIProcess',
]

COMMON_BUNDLE = 'Common'

# Pre-sort by length descending so the first match in derive_bundle is the
# longest one (longest-prefix-wins).
_SORTED_BUNDLE_PREFIXES = sorted(BUNDLE_PREFIXES, key=len, reverse=True)

# Bundle names used when emitting --split-by-directory output, in the order
# they appear in BUNDLE_PREFIXES, with COMMON_BUNDLE last. Each named bundle
# is emitted as GeneratedSerializers<name>.{mm,cpp}.
ALL_BUNDLES = [p.replace('/', '') for p in BUNDLE_PREFIXES] + [COMMON_BUNDLE]


def derive_bundle(input_file_path):
    """Return the bundle name for a .serialization.in input path.

    The match key is <path-with-extensions-stripped> relative to the repo;
    we look for the longest BUNDLE_PREFIXES entry that is a path-segment
    prefix of that key, anchored under any 'Source/WebKit/' ancestor. Files
    that don't live under Source/WebKit/ (e.g. WebCore-derived inputs) match
    nothing and route to the Common bundle.
    """
    parts = os.path.normpath(input_file_path).split(os.sep)
    # Locate Source/WebKit/ in the path; take everything after it (with the
    # double-stripped basename) as the relative key.
    rel_parts = None
    for i in range(len(parts) - 2):
        if parts[i] == 'Source' and parts[i + 1] == 'WebKit':
            rel_parts = parts[i + 2:]
            break
    if not rel_parts:
        return COMMON_BUNDLE
    # Strip both .in and .serialization from the trailing component so a
    # file-level prefix like 'Shared/WebCoreArgumentCodersMedia' matches.
    last = rel_parts[-1]
    last = os.path.splitext(last)[0]
    last = os.path.splitext(last)[0]
    rel_parts = rel_parts[:-1] + [last]
    rel_key = '/'.join(rel_parts)
    for prefix in _SORTED_BUNDLE_PREFIXES:
        if rel_key == prefix or rel_key.startswith(prefix + '/'):
            return prefix.replace('/', '')
    return COMMON_BUNDLE


def matches_bundle(item, bundle_filter):
    """Filter helper used by argument_coder_declarations and generate_impl."""
    if bundle_filter is None:
        return True
    return getattr(item, 'bundle', None) == bundle_filter


WEBKIT_SHARED_BUNDLES = {p.replace('/', '') for p in BUNDLE_PREFIXES if p.split('/')[0] in ('Shared', 'Platform')} | {COMMON_BUNDLE}


def webkit_shared_export(item):
    """The export macro for a serialized type or enum whose serializer is built with Shared/ and Platform/: the
    WebKitPlatform serializers, and the Shared, Platform and Common bundles."""
    if isinstance(item, SerializedEnum):
        is_webkit_platform = item.is_webkit_platform()
    else:
        # Nested types' coders are declared only in their bundle's file, so no other file can call them.
        if item.nested:
            return ''
        is_webkit_platform = item.webkit_platform
    if is_webkit_platform or item.bundle in WEBKIT_SHARED_BUNDLES:
        return 'WEBKIT_SHARED_EXPORT '
    return ''

# Supported type attributes:
#
# AdditionalEncoder - generate serializers for StreamConnectionEncoder in addition to IPC::Encoder.
# CreateUsing - use a custom function to call instead of the constructor or create.
# ConstructSubclass - use a subclass to construct the object. Do not include namespace.
# CustomHeader - don't include a header based on the struct/class name. Only needed for non-enum types.
# DisableMissingMemberCheck - do not check for attributes that are missed during serialization.
# Alias - this type is not a struct or class, but a typedef.
# Nested - this type is only serialized as a member of its parent, so work around the need for http://wg21.link/P0289 and don't forward declare it in the header.
# RefCounted - deserializer returns a std::optional<Ref<T>> instead of a std::optional<T>.
# RefCounted=Const - like RefCounted, but the deserializer returns a std::optional<Ref<const T>>, for types whose create() returns a Ref<const T>.
# UniqueRef - deserializer returns a std::optional<UniqueRef<T>> instead of a std::optional<T>, for types that must be heap allocated.
# LegacyPopulateFromEmptyConstructor - instead of calling a constructor with the members, call the empty constructor then insert the members one at a time.
# OptionSet - for enum classes, instead of only allowing deserialization of the exact values, allow deserialization of any bit combination of the values.
# RValue - serializer takes an rvalue reference, instead of an lvalue.
# Swift - also generate a Swift form of this struct, class, enum class or Variant using statement into IPCTypes in GeneratedSerializers.swift, for messages whose Swift receivers take Swift types. A RefCounted class becomes a final class, other structs and classes become structs. Enum values must be numbered in declaration order (bits in declaration order for an OptionSet), which the generated C++ checks. A bool enum class must list its two values. Not supported together with CreateUsing, whose function may check values that Swift would not.
# SwiftIPC - also generate a Swift form of this struct, class or integer enum class into IPCTypes in GeneratedIPCTypes.swift, with its coder in IPCWire.CxxName under its qualified C++ name, for Swift IPC messages. On the template: line of a tag type of WTF::ObjectIdentifier or WTF::AtomicObjectIdentifier, generates the identifier's Swift form there instead of in GeneratedSerializers.swift. Enum values must be numbered from 0 in declaration order, which the generated C++ checks. A struct or class must serialize at least one member. Not supported yet on OptionSet or bool enums, RefCounted classes or Variants, not supported on other templates or on a template: line under a condition, and not together with Swift, or with CreateUsing on the type or on a parent class.
# WebKitPlatform - put serializer into a file built as part of WebKitPlatform
# CustomEncoder - Only generate the decoder, not the encoder.
# WebKitSecureCodingClass - For webkit_secure_coding declarations that need a custom way of establishing the Obj-C class to instantiate (e.g. softlinked frameworks)
# Wrapper - use a wrapper class to get members and to construct for an external type
#
# Supported member attributes:
#
# BitField - work around the need for http://wg21.link/P0572 and don't check that the serialization order matches the memory layout.
# Const - decode into a const local and pass it to the constructor or create function as a const lvalue instead of moving it. Use this when the decoded value is only read during construction (e.g. a Vector passed to a std::span parameter), so that the borrow checker can see that the loan on it is guarded by const.
# EncodeRequestBody - Include the body of the WebCore::ResourceRequest when encoding (by default, it is omitted).
# Validator - additional C++ to validate the value when decoding
# NotSerialized - member is present in structure but intentionally not serialized.
# OptionalTupleBits - This member stores bits of whether each following member is serialized. Attribute must be immediately before members with OptionalTupleBit.
# OptionalTupleBit - The name of the bit indicating whether this member is serialized.
# SupportWKKeyedCoder - For webkit_secure_coding types, in addition to the preferred property list code path, support SupportWKKeyedCoder
# Precondition - Used to fail early from a decoder, for example if a soft linked framework is not present to decode a member

class Template(object):
    def __init__(self, template_type, namespace, name, enum_storage=None, swift_ipc=False):
        self.type = template_type
        self.namespace = namespace
        self.name = name
        self.enum_storage = enum_storage
        self.swift_ipc = swift_ipc

    def forward_declaration(self):
        if self.enum_storage:
            return f'{self.type} {self.name} : {self.enum_storage};'
        return f'{self.type} {self.name};'

    def specialization(self):
        return f'{self.namespace}::{self.name}'


class SerializedType(object):
    def __init__(self, struct_or_class, cf_type, namespace, name, parent_class_name, members, dictionary_members, condition, attributes, templates, other_metadata=None):
        self.struct_or_class = struct_or_class
        self.cf_type = cf_type
        self.to_cf_method = None
        self.from_cf_method = None
        self.forward_declaration = None
        self.custom_secure_coding_class = None
        self.namespace = namespace
        self.name = name
        self.parent_class_name = parent_class_name
        self.parent_class = None
        self.members = members
        self.dictionary_members = dictionary_members
        self.alias = None
        self.condition = condition
        self.encoders = ['Encoder']
        self.return_ref = False
        self.return_const_ref = False
        self.return_unique_ref = False
        self.construct_subclass = None
        self.create_using = False
        self.populate_from_empty_constructor = False
        self.nested = False
        self.rvalue = False
        self.webkit_platform = False
        self.members_are_subclasses = False
        self.custom_encoder = False
        self.support_wkkeyedcoder = False
        self.disableMissingMemberCheck = False
        self.debug_decoding_failure = False
        self.generic_wrapper = None
        self.gref_type = None
        self.bundle = None
        self.swift = False
        self.swift_ipc = False
        self.attribute_names = []
        if attributes is not None:
            for attribute in attributes.split(', '):
                if '=' in attribute:
                    key, value = attribute.split('=')
                    self.attribute_names.append(key)
                    if key == 'AdditionalEncoder':
                        self.encoders.append(value)
                    elif key == 'ConstructSubclass':
                        self.construct_subclass = value
                    elif key == 'CreateUsing':
                        self.create_using = value
                    elif key == 'Alias':
                        self.alias = value
                    elif key == 'ToCFMethod':
                        self.to_cf_method = value
                    elif key == 'FromCFMethod':
                        self.from_cf_method = value
                    elif key == 'ForwardDeclaration':
                        self.forward_declaration = value
                    elif key == 'WebKitSecureCodingClass':
                        self.custom_secure_coding_class = value
                    elif key == 'Wrapper':
                        self.generic_wrapper = value
                    elif key == 'RefCounted' and value == 'Const':
                        self.return_ref = True
                        self.return_const_ref = True
                    elif key == 'GRefPtrWrapped':
                        self.gref_type = value
                        self.generic_wrapper = f'{self.namespace}::{self.name}'
                    else:
                        raise Exception(f'Invalid attribute ({key}={value}) found on struct: {self.namespace}::{self.name}')
                else:
                    self.attribute_names.append(attribute)
                    if attribute == 'Nested':
                        self.nested = True
                    elif attribute == 'RefCounted':
                        self.return_ref = True
                    elif attribute == 'UniqueRef':
                        self.return_unique_ref = True
                    elif attribute == 'DisableMissingMemberCheck':
                        self.disableMissingMemberCheck = True
                    elif attribute == 'RValue':
                        self.rvalue = True
                    elif attribute == 'WebKitPlatform':
                        self.webkit_platform = True
                    elif attribute == 'LegacyPopulateFromEmptyConstructor':
                        self.populate_from_empty_constructor = True
                    elif attribute == 'CustomEncoder':
                        self.custom_encoder = True
                    elif attribute == 'SupportWKKeyedCoder':
                        self.support_wkkeyedcoder = True
                    elif attribute == 'DebugDecodingFailure':
                        self.debug_decoding_failure = True
                    elif attribute == 'Swift':
                        self.swift = True
                    elif attribute == 'SwiftIPC':
                        self.swift_ipc = True
                    elif attribute in ['CustomHeader']:
                        pass
                    else:
                        raise Exception(f'Invalid attribute ({attribute}) found on struct: {self.namespace}::{self.name}')
        self.templates = templates
        if other_metadata:
            if other_metadata == 'subclasses':
                self.members_are_subclasses = True
        if self.is_webkit_secure_coding_type():
            self.namespace = 'WebKit'
            self.webkit_platform = True

    def name_as_identifier(self):
        return re.sub(r'\W+', '_', self.name)

    def namespace_and_name(self):
        if self.gref_type is not None:
            return f'GRefPtr<{self.gref_type}>'
        if self.cf_type is not None:
            return f'{self.cf_type}Ref'
        if self.namespace is None:
            return self.name
        return f'{self.namespace}::{self.cpp_struct_or_class_name()}'

    def namespace_if_not_wtf_and_name(self):
        if self.namespace == 'WTF':
            return self.name
        if self.namespace is None:
            return self.name
        return f'{self.namespace}::{self.cpp_struct_or_class_name()}'

    def namespace_and_name_for_construction(self, specialization):
        fulltype = None
        if self.construct_subclass:
            fulltype = f'{self.namespace}::{self.construct_subclass}'
        elif self.generic_wrapper is not None:
            fulltype = self.generic_wrapper
        else:
            fulltype = self.namespace_and_name()
        if specialization:
            fulltype = f'{fulltype}<{specialization}>'
        return fulltype

    def cf_wrapper_type(self):
        return f'{self.namespace}::{self.name}'

    def name_declaration_for_serialized_type_info(self):
        if self.cf_type is not None:
            return f'{self.cf_type}Ref'
        if self.namespace == 'WTF':
            if self.name != "UUID":
                return self.name
        return self.namespace_and_name()

    def subclass_enum_name(self):
        result = ""
        if self.namespace:
            result += self.namespace + "_"
        return f'{result}{self.name}_Subclass'

    def function_name_for_enum(self):
        return 'isValidEnum'

    def can_assert_member_order_is_correct(self):
        if self.disableMissingMemberCheck:
            return False
        for member in self.members:
            if '()' in member.name:
                return False
            if '.' in member.name:
                return False
        return True

    def members_for_serialized_type_info(self):
        return self.serialized_members()

    def serialized_members(self):
        return list(filter(lambda member: 'NotSerialized' not in member.attributes, self.members))

    def has_optional_tuple_bits(self):
        if len(self.members) == 0:
            return False
        for member in self.members:
            if 'OptionalTupleBits' in member.attributes:
                return True
        return False

    def should_skip_forward_declare(self):
        return self.nested or self.templates or self.gref_type is not None

    def cpp_type_from_struct_or_class(self):
        if self.is_webkit_secure_coding_type():
            return 'class'
        return self.struct_or_class

    def cpp_struct_or_class_name(self):
        if self.is_webkit_secure_coding_type():
            return f'CoreIPC{self.name}'
        return self.name

    def is_webkit_secure_coding_type(self):
        return self.struct_or_class == 'webkit_secure_coding'

    def wrapper_for_webkit_secure_coding_type(self):
        copied_type = copy.copy(self)
        copied_type.struct_or_class = 'class'
        copied_type.name = self.cpp_struct_or_class_name()
        copied_type.dictionary_members = None
        return copied_type

    def enforce_opaque_ipc_types_usage(self):
        for member in self.members:
            if is_opaque_type(member.type):
                namespace_and_name = self.namespace_and_name()
                if not opaque_ipc_types.structure_param_tracked(namespace_and_name, member.name, member.type):
                    raise Exception(f"Justification needed in opaque_ipc_types.tracking.in: [] StructureParam {namespace_and_name}.{member.name} {member.type}")


class SerializedEnum(object):
    def __init__(self, namespace, name, underlying_type, valid_values, condition, attributes):
        self.namespace = namespace
        self.name = name
        self.underlying_type = underlying_type
        self.valid_values = valid_values
        self.condition = condition
        self.attributes = attributes
        self.bundle = None

    def namespace_and_name(self):
        if self.namespace is None:
            return self.name
        return f'{self.namespace}::{self.name}'

    def function_name(self):
        if self.is_option_set():
            return 'isValidOptionSet'
        return 'isValidEnum'

    def parameter(self):
        if self.is_option_set():
            return f'OptionSet<{self.namespace_and_name()}>'
        if self.underlying_type == 'bool':
            return 'uint8_t'
        return self.underlying_type

    def is_option_set(self):
        return 'OptionSet' in self.attributes

    def is_nested(self):
        return 'Nested' in self.attributes

    def is_webkit_platform(self):
        return 'WebKitPlatform' in self.attributes

    def attribute_list(self):
        return attribute_list(self.attributes)

    def is_swift(self):
        return 'Swift' in self.attribute_list()

    def is_swift_ipc(self):
        return 'SwiftIPC' in self.attribute_list()


def attribute_list(attributes):
    match = re.search(r'\[(.*)\]', attributes or '')
    if not match:
        return []
    return [attribute.strip() for attribute in match.group(1).split(',') if attribute.strip()]


class MemberVariable(object):
    def __init__(self, type, name, condition, attributes, namespace=None, is_subclass=False):
        assert type == type.strip(), f"MemberVariable({type} {name}) has invalid type '{type}'"
        assert name == name.strip(), f"MemberVariable({type} {name}) has invalid name '{name}'"
        self.type = type
        self.name = name
        self.condition = condition
        self.attributes = attributes
        self.namespace = namespace
        self.is_subclass = is_subclass

    def optional_tuple_bit(self):
        for attribute in self.attributes:
            match = re.search(r'OptionalTupleBit=(.*)', attribute)
            if match:
                bit, = match.groups()
                return bit
        return None

    def optional_tuple_bits(self):
        for attribute in self.attributes:
            if attribute == 'OptionalTupleBits':
                return True
        return False

    def is_const(self):
        return 'Const' in self.attributes

    def value_without_question_mark(self):
        value = self.name
        if self.value_is_optional():
            value = value[:-1]
        return value

    def ns_type_enum_value(self):
        value = self.value_without_question_mark()
        if value.startswith('Dictionary'):
            return 'Dictionary'
        if value.startswith('Array'):
            return 'Array'
        return value

    def array_contents(self):
        value = self.value_without_question_mark()
        if not value.startswith('Array'):
            return None
        match = re.search(r'(.*)<(.*)>', value)
        if match:
            array, contents = match.groups()
            if contents == 'String':
                return 'NSString'
            if contents == 'Data':
                return 'NSData'
            return contents
        return None

    def dictionary_contents(self):
        value = self.value_without_question_mark()
        if not value.startswith('Dictionary'):
            return None
        match = re.search(r'(.*)<(.*)>', value)
        if match:
            dictionary, contents = match.groups()
            match = re.search(r'(.*), (.*)', contents)
            if match:
                keys, values = match.groups()
                assert keys == 'String'
                return values
        return None

    def has_container_contents(self):
        return self.dictionary_contents() is not None or self.array_contents() is not None

    def ns_type(self):
        value = self.value_without_question_mark()
        if value == 'String':
            return 'NSString'
        if value.startswith('Dictionary'):
            return 'NSDictionary'
        if value == 'Data':
            return 'NSData'
        if value == 'Date':
            return 'NSDate'
        if value == 'Number':
            return 'NSNumber'
        if value == 'URL':
            return 'NSURL'
        if value == 'PersonNameComponents':
            return 'NSPersonNameComponents'
        if value.startswith('Array'):
            return 'NSArray'
        if value == 'Set':
            return 'NSSet'
        return value

    def ns_type_pointer(self):
        value = self.ns_type()
        if value == 'SecTrustRef':
            return value
        return f'{value} *'

    def type_check(self):
        value = self.ns_type()
        if value == 'SecTrustRef':
            return f'(m_{self.type} && CFGetTypeID((CFTypeRef)m_{self.type}.get()) == SecTrustGetTypeID())'
        return f'[m_{self.type} isKindOfClass:IPC::getClass<{value}>()]'

    def id_cast(self):
        value = self.ns_type()
        if value == 'SecTrustRef':
            return '(id)'
        return ''

    def dictionary_type(self):
        prefix = 'std::optional<' if self.value_is_optional() else ''
        suffix = '>' if self.value_is_optional() else ''
        if self.array_contents() is not None:
            return f'{prefix}Vector<RetainPtr<{self.array_contents()}>>{suffix}'
        if self.dictionary_contents() is not None:
            return f'{prefix}Vector<std::pair<String, RetainPtr<{self.dictionary_contents()}>>>{suffix}'
        return f'RetainPtr<{self.ns_type()}>'

    def value_is_optional(self):
        return self.name.endswith('?')


class EnumMember(object):
    def __init__(self, name, condition):
        self.name = name
        self.condition = condition


class ConditionalForwardDeclaration(object):
    def __init__(self, declaration, condition):
        self.declaration = declaration
        self.condition = condition

    def __lt__(self, other):
        if self.declaration != other.declaration:
            return self.declaration < other.declaration
        def condition_str(condition):
            return "" if condition is None else condition
        return condition_str(self.condition) < condition_str(other.condition)

    def __eq__(self, other):
        return other and self.declaration == other.declaration and self.condition == other.condition

    def __hash__(self):
        return hash((self.declaration, self.condition))


class ConditionalHeader(object):
    def __init__(self, header, condition, webkit_platform=False, secure_coding=False):
        self.header = header
        self.condition = condition
        self.webkit_platform = webkit_platform
        self.secure_coding = secure_coding

    def __lt__(self, other):
        # *SoftLink.h headers must be included after all other headers.
        self_soft_link = self.header.endswith('SoftLink.h>')
        other_soft_link = other.header.endswith('SoftLink.h>')
        if self_soft_link != other_soft_link:
            return other_soft_link
        if self.header != other.header:
            return self.header < other.header
        def condition_str(condition):
            return "" if condition is None else condition
        return condition_str(self.condition) < condition_str(other.condition)

    def __eq__(self, other):
        return other and self.header == other.header and self.condition == other.condition and self.webkit_platform == other.webkit_platform

    def __hash__(self):
        return hash((self.header, self.condition))


class UsingStatement(object):
    def __init__(self, name, alias_lines, condition, attributes=None):
        self.name = name
        self.alias_lines = alias_lines
        self.condition = condition
        self.attributes = attributes

    def is_swift(self):
        return 'Swift' in attribute_list(self.attributes)

    def is_swift_ipc(self):
        return 'SwiftIPC' in attribute_list(self.attributes)

    def enforce_opaque_ipc_types_usage(self):
        for alias_line in self.alias_lines:
            if alias_line.strip().startswith('#'):
                continue

            cleaned_line = alias_line.strip().rstrip(',;')

            # Support multi-line using statements
            if not cleaned_line or cleaned_line in ['Variant<', '>']:
                continue

            if is_opaque_type(cleaned_line):
                if not opaque_ipc_types.alias_param_tracked(self.name, cleaned_line):
                    raise Exception(f"Justification needed in opaque_ipc_types.tracking.in: [] AliasParam {self.name} {cleaned_line}")


class ObjCWrappedType(object):
    def __init__(self, ns_type, wrapper, condition):
        self.ns_type = ns_type
        self.wrapper = wrapper
        self.condition = condition


def sanitize_string_for_variable_name(string):
    return string.replace('()', '').replace('.', '')

_license_header = """/*
 * Copyright (C) 2022-2023 Apple Inc. All rights reserved.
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


def one_argument_coder_declaration_cf(type):
    result = []
    result.append('')
    if type.condition is not None:
        result.append(f'#if {type.condition}')
    name_with_template = type.namespace_and_name()
    result.append(f'template<> struct {webkit_shared_export(type)}ArgumentCoder<{name_with_template}> {{')
    for encoder in type.encoders:
        result.append(f'    static void encode({encoder}&, {name_with_template});')
    result.append('};')
    result.append(f'template<> struct {webkit_shared_export(type)}ArgumentCoder<RetainPtr<{name_with_template}>> {{')
    for encoder in type.encoders:
        result.append(f'    static void encode({encoder}&, const RetainPtr<{name_with_template}>&);')
    result.append(f'    static std::optional<RetainPtr<{name_with_template}>> decode(Decoder&);')
    result.append('};')
    if type.condition is not None:
        result.append('#endif')
    return result


def one_argument_coder_declaration(type, template_argument):
    if type.cf_type is not None:
        return one_argument_coder_declaration_cf(type)
    result = []
    result.append('')
    if type.condition is not None:
        result.append(f'#if {type.condition}')
    name_with_template = type.namespace_and_name()
    if template_argument is not None:
        name_with_template = f'{name_with_template}<{template_argument.namespace}::{template_argument.name}>'
    result.append(f'template<> struct {webkit_shared_export(type)}ArgumentCoder<{name_with_template}> {{')
    for encoder in type.encoders:
        if type.rvalue:
            result.append(f'    static void encode({encoder}&, {name_with_template}&&);')
        else:
            result.append(f'    static void encode({encoder}&, const {name_with_template}&);')
    if type.return_ref:
        result.append(f'    static std::optional<Ref<{"const " if type.return_const_ref else ""}{name_with_template}>> decode(Decoder&);')
    elif type.return_unique_ref:
        result.append(f'    static std::optional<UniqueRef<{name_with_template}>> decode(Decoder&);')
    else:
        result.append(f'    static std::optional<{name_with_template}> decode(Decoder&);')
    result.append('};')
    if type.condition is not None:
        result.append('#endif')
    return result


def argument_coder_declarations(serialized_types, skip_nested, webkit_platform, bundle_filter=None):
    result = []
    for type in serialized_types:
        if type.nested == skip_nested:
            continue
        if (webkit_platform is not None and type.webkit_platform != webkit_platform):
            continue
        if not matches_bundle(type, bundle_filter):
            continue
        if type.templates:
            for template in type.templates:
                result.extend(one_argument_coder_declaration(type, template))
        else:
            result.extend(one_argument_coder_declaration(type, None))
    return result


def typenames(alias):
    return ', '.join(['typename' for x in range(alias.count(',') + 1)])


def remove_template_parameters(alias):
    match = re.search(r'(struct|class) ([^<]*)<', alias)
    assert match
    return match.groups()[1]


def remove_alias_struct_or_class(alias):
    match = re.search(r'(struct|class) (.*)', alias)
    assert match
    return match.groups()[1].replace(',', ', ')


def alias_struct_or_class(alias):
    match = re.search(r'(struct|class) (.*)', alias)
    assert match
    return match.groups()[0]


def get_alias_namespace(alias):
    match = re.search(r'[ ,()<>]+([A-Za-z0-9_]+)::[A-Za-z0-9_]+', alias)
    if(match):
        return match.groups()[0]
    else:
        return None


def generate_forward_declarations(serialized_types, serialized_enums, additional_forward_declarations):
    result = []
    result.append('')
    serialized_enums_by_namespace = dict()
    serialized_types_by_namespace = dict()
    template_types_by_namespace = dict()
    for enum in serialized_enums:
        if enum.is_nested():
            continue
        if enum.namespace in serialized_enums_by_namespace:
            serialized_enums_by_namespace[enum.namespace] += [enum, ]
        else:
            serialized_enums_by_namespace[enum.namespace] = [enum, ]
    for type in serialized_types:
        for template in type.templates:
            if template.namespace in template_types_by_namespace:
                template_types_by_namespace[template.namespace] += [template, ]
            else:
                template_types_by_namespace[template.namespace] = [template, ]
        if type.should_skip_forward_declare():
            continue
        if type.alias is None and type.cf_type is not None:
            continue
        if type.namespace in serialized_types_by_namespace:
            serialized_types_by_namespace[type.namespace] += [type, ]
        else:
            serialized_types_by_namespace[type.namespace] = [type, ]
    all_namespaces = set(serialized_enums_by_namespace.keys())
    all_namespaces = all_namespaces.union(set(serialized_types_by_namespace.keys()))
    all_namespaces = all_namespaces.union(set(template_types_by_namespace.keys()))
    for namespace in sorted(all_namespaces, key=lambda x: (x is None, x)):
        if namespace is not None:
            # A type named from the global namespace, like ::WebGPU::TextureFormat, is forward declared in it.
            result.append(f'namespace {namespace.removeprefix("::")} {{')
        for enum in serialized_enums_by_namespace.get(namespace, []):
            if enum.condition is not None:
                result.append(f'#if {enum.condition}')
            result.append(f'enum class {enum.name} : {enum.underlying_type};')
            if enum.condition is not None:
                result.append('#endif')
        for type in serialized_types_by_namespace.get(namespace, []):
            if type.condition is not None:
                result.append(f'#if {type.condition}')
            if type.cf_type is None and type.alias is None:
                name = type.cpp_struct_or_class_name()
                less_than_index = name.find('<')
                if less_than_index == -1:
                    result.append(f'{type.cpp_type_from_struct_or_class()} {name};')
                else:
                    result.append(f'template<typename> {type.cpp_type_from_struct_or_class()} {name[:less_than_index]};')
            if type.condition is not None:
                result.append('#endif')
        for template in template_types_by_namespace.get(namespace, []):
            result.append(template.forward_declaration())
        if namespace is not None:
            result.append('}')
        result.append('')
    for declaration in additional_forward_declarations:
        if declaration.condition is not None:
            result.append(f'#if {declaration.condition}')
        result.append(declaration.declaration + ';')
        if declaration.condition is not None:
            result.append('#endif')
    for namespace in sorted(all_namespaces, key=lambda x: (x is None, x)):
        for type in serialized_types_by_namespace.get(namespace, []):
            if type.alias is not None:
                if type.condition is not None:
                    result.append(f'#if {type.condition}')
                if namespace is not None:
                    result.append(f'namespace {namespace.removeprefix("::")} {{')

                if namespace is None or get_alias_namespace(type.alias) is None or get_alias_namespace(type.alias) == type.namespace:
                    result.append(f'template<{typenames(type.alias)}> {alias_struct_or_class(type.alias)} {remove_template_parameters(type.alias)};')
                result.append(f'using {type.name} = {remove_alias_struct_or_class(type.alias)};')

                if namespace is not None:
                    result.append('}')
                if type.condition is not None:
                    result.append('#endif')
    return result


def generate_header(serialized_types, serialized_enums, additional_forward_declarations):
    result = []
    result.append(_license_header)
    result.append('#pragma once')
    result.append('')
    result.append('#include "WebKitSharedExportMacros.h"')
    for header in ['<wtf/ArgumentCoder.h>', '<wtf/OptionSet.h>', '<wtf/Ref.h>', '<wtf/RetainPtr.h>']:
        result.append(f'#include {header}')

    result.append('#if USE(CF)')
    result.append('#ifdef __swift__')
    result.append('#include <Security/SecTrust.h>')
    result.append('#else')
    result.append('typedef struct CF_BRIDGED_TYPE(id) __SecTrust *SecTrustRef;')
    result.append('#endif')
    result.append('#endif')

    result.append('#if USE(GLIB)')
    result.append('#include <wtf/glib/GRefPtr.h>')
    result.append('#endif')

    result += generate_forward_declarations(serialized_types, serialized_enums, additional_forward_declarations)
    result.append('')
    result.append('namespace IPC {')
    result.append('')
    result.append('class Decoder;')
    result.append('class Encoder;')
    result.append('class StreamConnectionEncoder;')
    result = result + argument_coder_declarations(serialized_types, True, None)
    result.append('')
    result.append('} // namespace IPC\n')
    result.append('')
    result.append('namespace WTF {')
    result.append('')
    for enum in serialized_enums:
        if enum.is_nested():
            continue
        if enum.underlying_type == 'bool':
            continue
        if enum.condition is not None:
            result.append(f'#if {enum.condition}')
        result.append(f'template<> {webkit_shared_export(enum)}bool {enum.function_name()}<{enum.namespace_and_name()}>({enum.parameter()});')
        if enum.condition is not None:
            result.append('#endif')
    result.append('')
    result.append('} // namespace WTF')
    result.append('')
    return '\n'.join(result)


def resolve_inheritance(serialized_types):
    result = []
    for serialized_type in serialized_types:
        if serialized_type.parent_class_name is not None:
            for possible_parent in serialized_types:
                if possible_parent.namespace_and_name() == serialized_type.parent_class_name:
                    serialized_type.parent_class = possible_parent
                    break
        result.append(serialized_type)
    return result


def check_type_members(type, checking_parent_class):
    result = []
    if type.parent_class is not None:
        result = check_type_members(type.parent_class, True)
    for member in type.members:
        if member.condition is not None:
            result.append(f'#if {member.condition}')
        result.append(f'    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.{member.name})>, {member.type}>);')
        if member.condition is not None:
            result.append('#endif')
    for member in type.dictionary_members:
        result.append(f'    static_assert(std::is_same_v<std::remove_cvref_t<decltype(instance.m_{member.type})>, {member.dictionary_type()}>);')
    if type.can_assert_member_order_is_correct():
        # FIXME: Add this check for types with parent classes, too.
        if type.parent_class is None and not checking_parent_class:
            result.append(f'    struct ShouldBeSameSizeAs{type.name_as_identifier()} : public VirtualTableAndRefCountOverhead<std::is_polymorphic_v<{type.namespace_and_name()}>, {"true" if type.return_ref else "false"}> {{')
            for member in type.members:
                if member.condition is not None:
                    result.append(f'#if {member.condition}')
                result.append(f'        {member.type} {member.name}{" : 1" if "BitField" in member.attributes else ""};')
                if member.condition is not None:
                    result.append('#endif')
            for member in type.dictionary_members:
                result.append(f'        {member.dictionary_type()} {member.type};')
            result.append('    };')
            result.append(f'    static_assert(sizeof(ShouldBeSameSizeAs{type.name_as_identifier()}) == sizeof({type.namespace_and_name()}));')
        result.append('    static_assert(IsIncreasing < 0')
        for member in type.members:
            if 'BitField' in member.attributes:
                continue
            if member.condition is not None:
                result.append(f'#if {member.condition}')
            result.append(f'        , offsetof({type.namespace_and_name()}, {member.name})')
            if member.condition is not None:
                result.append('#endif')
        for member in type.dictionary_members:
            result.append(f'        , offsetof({type.namespace_and_name()}, m_{member.type})')
        result.append(f'    >);')
    if type.has_optional_tuple_bits():
        serialized_members = type.serialized_members()
        optional_tuple_state = None
        for i in range(len(serialized_members)):
            member = serialized_members[i]
            if member.optional_tuple_bits():
                result.append(f'    static_assert(static_cast<uint64_t>({serialized_members[i + 1].optional_tuple_bit()}) == 1);')
                result.append('    static_assert(BitsInIncreasingOrder<')
                optional_tuple_state = 'begin'
            elif member.optional_tuple_bit():
                if member.condition is not None:
                    result.append(f'#if {member.condition}')
                result.append(f'        {", " if optional_tuple_state == "middle" else ""}static_cast<uint64_t>({member.optional_tuple_bit()})')
                if member.condition is not None:
                    result.append('#endif')
                optional_tuple_state = 'middle'
            elif optional_tuple_state == 'middle':
                result.append('    >::value);')
                optional_tuple_state = None
        if optional_tuple_state == 'middle':
            result.append('    >::value);')
            optional_tuple_state = None
    result.append('')
    return result


def encode_cf_type(type):
    result = []
    if type.from_cf_method is not None:
        result.append(f'    encoder << {type.from_cf_method}(instance);')
    else:
        result.append(f'    encoder << {type.cf_wrapper_type()} {{ instance }};')
    return result


def encode_type(type):
    if type.cf_type is not None:
        return encode_cf_type(type)
    result = []
    if type.parent_class is not None:
        result = result + encode_type(type.parent_class)
    for member in type.serialized_members():
        if member.condition is not None:
            result.append(f'#if {member.condition}')
        if member.is_subclass:
            result.append(f'    if (auto* subclass = dynamicDowncast<{member.namespace}::{member.name}>(instance)) {{')
            result.append(f'        encoder << {type.subclass_enum_name()}::{member.name};')
            if type.rvalue:
                result.append('        encoder << WTF::move(*subclass);')
            else:
                result.append('        encoder << *subclass;')
            result.append('        return;')
            result.append('    }')
        elif member.optional_tuple_bits():
            result.append(f'    encoder << instance.{member.name};')
            bits_variable_name = member.name
        elif member.optional_tuple_bit() is not None:
            result.append(f'    if (instance.{bits_variable_name} & {member.optional_tuple_bit()})')
            result.append(f'        encoder << instance.{member.name};')
        else:
            if not opaque_ipc_types.structure_webcontent_dispatchable(type.namespace_and_name(), member.name, member.type):
                result.append('    ASSERT(!isInWebProcess());')
            if type.rvalue and '()' not in member.name:
                if 'EncodeRequestBody' in member.attributes:
                    result.append(f'    RefPtr {member.name}Body = instance.{member.name}.httpBody();')
                result.append(f'    encoder << WTF::move(instance.{member.name});')
                if 'EncodeRequestBody' in member.attributes:
                    result.append(f'    encoder << IPC::FormDataReference {{ WTF::move({member.name}Body) }};')
            else:
                result.append(f'    encoder << instance.{member.name};')
                if 'EncodeRequestBody' in member.attributes:
                    result.append(f'    encoder << IPC::FormDataReference {{ instance.{member.name}.httpBody() }};')
        if member.condition is not None:
            result.append('#endif')
    for member in type.dictionary_members:
        result.append(f'    encoder << instance.m_{member.type};')

    return result


def decode_cf_type(type):
    result = []
    result.append('    auto isEngaged = decoder.template decode<bool>();')
    result.append('    if (!isEngaged)')
    result.append('        return std::nullopt;')
    result.append('    if (!*isEngaged)')
    result.append('        return { nullptr };')
    result.append(f'    auto result = decoder.decode<{type.cf_wrapper_type()}>();')
    result.append('    if (!decoder.isValid()) [[unlikely]]')
    result.append('        return std::nullopt;')
    if type.to_cf_method is not None:
        result.append(f'    return {type.to_cf_method};')
    else:
        result.append('    return result->toCF();')
    return result


_members_are_subclasses_by_name_cache = (None, None)


def should_decode_ref(member, serialized_types):
    # This is called for every member of every serialized type, so build the name lookup once per
    # list of serialized types instead of scanning the whole list each time.
    global _members_are_subclasses_by_name_cache
    cached_types, members_are_subclasses_by_name = _members_are_subclasses_by_name_cache
    if cached_types is not serialized_types:
        members_are_subclasses_by_name = {}
        for serialized_type in serialized_types:
            members_are_subclasses_by_name.setdefault(serialized_type.namespace_and_name(), serialized_type.members_are_subclasses)
        _members_are_subclasses_by_name_cache = (serialized_types, members_are_subclasses_by_name)
    return members_are_subclasses_by_name.get(member.type, False)


def decode_type(type, serialized_types):
    if type.cf_type is not None:
        return decode_cf_type(type)

    result = []
    if type.parent_class is not None:
        result = result + decode_type(type.parent_class, serialized_types)

    if type.members_are_subclasses:
        result.append(f'    auto type = decoder.decode<{type.subclass_enum_name()}>();')
        result.append('    UNUSED_PARAM(type);')
        result.append('    if (!decoder.isValid()) [[unlikely]]')
        result.append('        return std::nullopt;')
        result.append('')

    if type.has_optional_tuple_bits() and type.populate_from_empty_constructor:
        if type.return_unique_ref:
            raise Exception(f'UniqueRef is not supported together with OptionalTupleBits and LegacyPopulateFromEmptyConstructor: {type.namespace_and_name()}')
        result.append(f'    {type.namespace_and_name()} result;')

    if type.debug_decoding_failure:
        result.append('    bool addedDecodingFailureIndex = false;')

    for i in range(len(type.serialized_members())):
        member = type.serialized_members()[i]
        if member.condition is not None:
            result.append(f'#if {member.condition}')
        sanitized_variable_name = sanitize_string_for_variable_name(member.name)
        if member.is_const():
            if member.is_subclass or member.optional_tuple_bits() or member.optional_tuple_bit() is not None or 'EncodeRequestBody' in member.attributes:
                raise Exception(f'{type.namespace_and_name()}: member {member.name}: Const is not supported together with OptionalTupleBits, OptionalTupleBit, or EncodeRequestBody')
            if type.populate_from_empty_constructor:
                raise Exception(f'{type.namespace_and_name()}: member {member.name}: Const is not supported on types with LegacyPopulateFromEmptyConstructor')
        for attribute in member.attributes:
            precondition = re.search(r'Precondition=\'(.*)\'', attribute)
            if precondition:
                condition, = precondition.groups()
                result.append(f'    if (!({condition}))')
                result.append('        return std::nullopt;')
                break
            else:
                condition = re.search(r'Precondition', attribute)
                assert not condition
        if member.is_subclass:
            result.append(f'    if (type == {type.subclass_enum_name()}::{member.name}) {{')
            typename = f'{member.namespace}::{member.name}'
            result.append(f'        auto result = decoder.decode<Ref<{typename}>>();')
            result.append('        if (!decoder.isValid()) [[unlikely]]')
            result.append('            return std::nullopt;')
            result.append('        return WTF::move(*result);')
            result.append('    }')
        elif member.optional_tuple_bits():
            bits_name = sanitized_variable_name
            result.append(f'    auto {bits_name} = decoder.decode<{member.type}>();')
            result.append(f'    if (!{bits_name})')
            result.append('        return std::nullopt;')
            if type.populate_from_empty_constructor:
                result.append(f'    result.{member.name} = *{bits_name};')
        elif member.optional_tuple_bit() is not None:
            if type.populate_from_empty_constructor:
                result.append(f'    if (*{bits_name} & {member.optional_tuple_bit()}) {{')
                result.append(f'        if (auto deserialized = decoder.decode<{member.type}>())')
                result.append(f'            result.{sanitized_variable_name} = WTF::move(*deserialized);')
                result.append('        else')
                result.append('            return std::nullopt;')
                result.append('    }')
            else:
                result.append('')
                result.append(f'    {member.type} {sanitized_variable_name} {{ }};')
                result.append(f'    if (*{bits_name} & {member.optional_tuple_bit()}) {{')
                result.append(f'        if (auto deserialized = decoder.decode<{member.type}>())')
                result.append(f'            {sanitized_variable_name} = WTF::move(*deserialized);')
                result.append('        else')
                result.append('            return std::nullopt;')
                result.append('    }')
        else:
            const_qualifier = 'const ' if member.is_const() else ''
            if should_decode_ref(member, serialized_types):
                result.append(f'    {const_qualifier}auto {sanitized_variable_name} = decoder.decode<Ref<{member.type}>>();')
            else:
                result.append(f'    {const_qualifier}auto {sanitized_variable_name} = decoder.decode<{member.type}>();')
            if 'EncodeRequestBody' in member.attributes:
                result.append(f'    if ({sanitized_variable_name}) {{')
                result.append(f'        if (auto {sanitized_variable_name}Body = decoder.decode<IPC::FormDataReference>())')
                result.append(f'            {sanitized_variable_name}->setHTTPBody({sanitized_variable_name}Body->takeData());')
                result.append('    }')
            if type.debug_decoding_failure:
                result.append(f'    if (!{sanitized_variable_name} && !addedDecodingFailureIndex) [[unlikely]] {{')
                result.append(f'        decoder.addIndexOfDecodingFailure({str(i)});')
                result.append('        addedDecodingFailureIndex = true;')
                result.append('    }')
        for attribute in member.attributes:
            match = re.search(r'Validator=\'(.*)\'', attribute)
            if match:
                validator, = match.groups()
                result.append('    if (!decoder.isValid()) [[unlikely]]')
                result.append('        return std::nullopt;')
                result.append('')
                result.append(f'    if (!({validator})) {{')
                result.append('#if ENABLE(IPC_TESTING_API)')
                result.append(f'        decoder.setErrorString("Validation failed: {validator}"_s);')
                result.append('#endif')
                result.append('        return std::nullopt;')
                result.append(f'    }}')
                continue
            else:
                match = re.search(r'Validator', attribute)
                assert not match
        if member.condition is not None:
            result.append('#endif')

    for member in type.dictionary_members:
        result.append(f'    auto {member.type} = decoder.decode<{member.dictionary_type()}>();')
        result.append(f'    if (!{member.type})')
        result.append('        return std::nullopt;')
        # FIXME: Add question marks to the serialization.in files and add these checks here:
        # if not member.value_is_optional() and member.array_contents() is None and member.dictionary_contents() is None:
        #    result.append('    if (!*{member.type})')
        #    result.append('        return std::nullopt;')
        result.append('')

    return result


def indent(indentation):
    return '    ' * indentation


def construct_type(type, specialization, indentation):
    result = []
    fulltype = type.namespace_and_name_for_construction(specialization)
    if type.create_using:
        result.append(f'{indent(indentation)}{fulltype}::{type.create_using}(')
    elif type.return_ref:
        result.append(f'{indent(indentation)}{fulltype}::create(')
    elif type.return_unique_ref:
        result.append(f'{indent(indentation)}makeUniqueRef<{fulltype}>(')
    else:
        result.append(f'{indent(indentation)}{fulltype} {{')
    if type.parent_class is not None:
        result = result + construct_type(type.parent_class, specialization, indentation + 1)
        if len(type.members) != 0:
            result[-1] += ','
    serialized_members = type.serialized_members()
    for i in range(len(serialized_members)):
        member = serialized_members[i]
        if member.condition is not None:
            result.append(f'#if {member.condition}')
        separator = '' if i == len(serialized_members) - 1 else ','
        variable_name = sanitize_string_for_variable_name(member.name)
        if member.is_const():
            result.append(f'{indent(indentation + 1)}*{variable_name}{separator}')
        else:
            result.append(f'{indent(indentation + 1)}WTF::move({"" if member.optional_tuple_bit() else "*"}{variable_name}){separator}')
        if member.condition is not None:
            result.append('#endif')
    for i in range(len(type.dictionary_members)):
        member = type.dictionary_members[i]
        result.append(f'{indent(indentation + 1)}WTF::move(*{member.type}){"," if i < len(type.dictionary_members) - 1 else ""}')
    if type.create_using or type.return_ref or type.return_unique_ref:
        result.append(indent(indentation) + ')')
    else:
        result.append(indent(indentation) + '}')
    return result


def generate_one_impl(type, template_argument, serialized_types):
    result = []
    name_with_template = type.namespace_and_name()
    if template_argument is not None:
        name_with_template = f'{name_with_template}<{template_argument.namespace}::{template_argument.name}>'
    if type.condition is not None:
        result.append(f'#if {type.condition}')

    if type.members_are_subclasses:
        result.append(f'enum class {type.subclass_enum_name()} : IPC::EncodedVariantIndex {{')
        for idx in range(0, len(type.members)):
            member = type.members[idx]
            if member.condition is not None:
                result.append(f'#if {member.condition}')
            if idx == 0:
                result.append(f'    {member.name}')
            else:
                result.append(f'    , {member.name}')
            if member.condition is not None:
                result.append('#endif')
        result.append('};')
        result.append('')
    for encoder in type.encoders:
        if type.custom_encoder:
            continue
        if type.members_are_subclasses:
            result.append('IGNORE_WARNINGS_BEGIN("missing-noreturn")')
        instanceArgName = 'instance' if type.generic_wrapper is None else 'passedInstance'
        if type.cf_type is not None:
            result.append(f'void ArgumentCoder<{name_with_template}>::encode({encoder}& encoder, {name_with_template} {instanceArgName})')
        elif type.rvalue:
            result.append(f'void ArgumentCoder<{name_with_template}>::encode({encoder}& encoder, {name_with_template}&& {instanceArgName})')
        else:
            result.append(f'void ArgumentCoder<{name_with_template}>::encode({encoder}& encoder, const {name_with_template}& {instanceArgName})')
        result.append('{')
        if type.gref_type is not None:
            result.append(f'    if (!{instanceArgName}) {{')
            result.append('        encoder << false;')
            result.append('        return;')
            result.append('    }')
            result.append('    encoder << true;')
        if type.generic_wrapper is not None:
            if type.rvalue:
                result.append(f'    auto instance = {type.generic_wrapper}(WTF::move({instanceArgName}));')
            else:
                result.append(f'    auto instance = {type.generic_wrapper}({instanceArgName});')
        if not type.members_are_subclasses and type.cf_type is None:
            result = result + check_type_members(type, False)
        result = result + encode_type(type)
        if type.members_are_subclasses:
            result.append('    ASSERT_NOT_REACHED();')
        result.append('}')
        if type.members_are_subclasses:
            result.append('IGNORE_WARNINGS_END')
        result.append('')
    if type.cf_type is not None:
        for encoder in type.encoders:
            result.append(f'void ArgumentCoder<RetainPtr<{name_with_template}>>::encode({encoder}& encoder, const RetainPtr<{name_with_template}>& retainPtr)')
            result.append('{')
            result.append('    if (!retainPtr) {')
            result.append('        encoder << false;')
            result.append('        return;')
            result.append('    }')
            result.append('    encoder << true;')
            result.append(f'    ArgumentCoder<{name_with_template}>::encode(encoder, retainPtr.get());')
            result.append('}')
            result.append('')
    if type.cf_type is not None:
        result.append(f'std::optional<RetainPtr<{name_with_template}>> ArgumentCoder<RetainPtr<{name_with_template}>>::decode(Decoder& decoder)')
    elif type.return_ref:
        result.append(f'std::optional<Ref<{"const " if type.return_const_ref else ""}{name_with_template}>> ArgumentCoder<{name_with_template}>::decode(Decoder& decoder)')
    elif type.return_unique_ref:
        result.append(f'std::optional<UniqueRef<{name_with_template}>> ArgumentCoder<{name_with_template}>::decode(Decoder& decoder)')
    else:
        result.append(f'std::optional<{name_with_template}> ArgumentCoder<{name_with_template}>::decode(Decoder& decoder)')
    result.append('{')
    if type.gref_type is not None:
        result.append('    auto isEngaged = decoder.decode<bool>();')
        result.append('    if (!isEngaged) [[unlikely]]')
        result.append('        return std::nullopt;')
        result.append('    if (!*isEngaged)')
        result.append(f'        return GRefPtr<{type.gref_type}> {{ }};')
    result = result + decode_type(type, serialized_types)
    if type.cf_type is None:
        if not type.members_are_subclasses:
            result.append('    if (!decoder.isValid()) [[unlikely]]')
            result.append('        return std::nullopt;')
            if type.populate_from_empty_constructor and not type.has_optional_tuple_bits():
                if type.return_unique_ref:
                    result.append(f'    auto result = makeUniqueRef<{name_with_template}>();')
                else:
                    result.append(f'    {name_with_template} result;')
                for member in type.serialized_members():
                    if member.condition is not None:
                        result.append(f'#if {member.condition}')
                    result.append(f'    result{"->" if type.return_unique_ref else "."}{member.name} = WTF::move(*{member.name});')
                    if member.condition is not None:
                        result.append('#endif')
                result.append('    return { WTF::move(result) };')
            elif type.has_optional_tuple_bits() and type.populate_from_empty_constructor:
                result.append('    return { WTF::move(result) };')
            else:
                result.append('    return {')
                if template_argument:
                    result = result + construct_type(type, template_argument.specialization(), 2)
                else:
                    result = result + construct_type(type, None, 2)
                result.append('    };')
        else:
            result.append('    ASSERT_NOT_REACHED();')
            result.append('    return std::nullopt;')
    result.append('}')
    result.append('')
    if type.condition is not None:
        result.append('#endif')
        result.append('')
    return result


def generate_impl(serialized_types, serialized_enums, headers, generating_webkit_platform_impl, objc_wrapped_types, bundle_filter=None):
    result = []
    result.append(_license_header)
    result.append('#include "config.h"')
    if bundle_filter is not None:
        # Bundles only get their own inputs' headers, so include what the generated code uses directly.
        result.append('#include "ArgumentCoders.h"')
        if any('StreamConnectionEncoder' in type.encoders for type in serialized_types if matches_bundle(type, bundle_filter)):
            result.append('#include "StreamConnectionEncoder.h"')
        if any('EncodeRequestBody' in member.attributes for type in serialized_types if matches_bundle(type, bundle_filter) for member in type.members):
            result.append('#include "FormDataReference.h"')
        result.append('#include <wtf/RuntimeApplicationChecks.h>')
    result.append('#include "GeneratedSerializers.h"')
    result.append('#include "GeneratedWebKitSecureCoding.h"')
    result.append('#include <wtf/IsIncreasing.h>')
    result.append('')
    for header in headers:
        if header.webkit_platform != generating_webkit_platform_impl:
            continue
        if header.condition is not None:
            result.append(f'#if {header.condition}')
        result.append(f'#include {header.header}')
        if header.condition is not None:
            result.append('#endif')
    result.append('')
    result.append('template<uint64_t...> struct BitsInIncreasingOrder;')
    result.append('template<uint64_t onlyBit> struct BitsInIncreasingOrder<onlyBit> {')
    result.append('    static constexpr bool value = true;')
    result.append('};')
    result.append('template<uint64_t firstBit, uint64_t secondBit, uint64_t... remainingBits> struct BitsInIncreasingOrder<firstBit, secondBit, remainingBits...> {')
    result.append('    static constexpr bool value = firstBit == secondBit >> 1 && BitsInIncreasingOrder<secondBit, remainingBits...>::value;')
    result.append('};')
    result.append('')
    result.append('template<bool, bool> struct VirtualTableAndRefCountOverhead;')
    result.append('template<> struct VirtualTableAndRefCountOverhead<true, true> : public RefCounted<VirtualTableAndRefCountOverhead<true, true>> {')
    result.append('    virtual ~VirtualTableAndRefCountOverhead() { }')
    result.append('};')
    result.append('template<> struct VirtualTableAndRefCountOverhead<false, true> : public RefCounted<VirtualTableAndRefCountOverhead<false, true>> { };')
    result.append('template<> struct VirtualTableAndRefCountOverhead<true, false> {')
    result.append('    virtual ~VirtualTableAndRefCountOverhead() { }')
    result.append('};')
    result.append('template<> struct VirtualTableAndRefCountOverhead<false, false> { };')
    result.append('')
    # GCC and Clang>=18 are less generous with their interpretation of "Use of the offsetof macro
    # with a type other than a standard-layout class is conditionally-supported".
    result.append('IGNORE_WARNINGS_BEGIN("invalid-offsetof")')
    result.append('')
    result.append('namespace IPC {')
    result.append('')

    for type in objc_wrapped_types:
        if type.condition is not None:
            result.append(f'#if {type.condition}')
        result.append(f'template<> void encodeObjectDirectly<{type.ns_type}>(IPC::Encoder& encoder, {type.ns_type} *instance)')
        result.append('{')
        result.append(f'    encoder << (instance ? std::optional(WebKit::{type.wrapper}(instance)) : std::nullopt);')
        result.append('}')
        result.append('')
        result.append(f'template<> std::optional<RetainPtr<id>> decodeObjectDirectly<{type.ns_type}>(IPC::Decoder& decoder)')
        result.append('{')
        result.append(f'    auto result = decoder.decode<std::optional<WebKit::{type.wrapper}>>();')
        result.append('    if (!result)')
        result.append('        return std::nullopt;')
        result.append('    return *result ? (*result)->toID() : nullptr;')
        result.append('}')
        if type.condition is not None:
            result.append(f'#endif // {type.condition}')
        result.append('')

    result = result + argument_coder_declarations(serialized_types, False, generating_webkit_platform_impl, bundle_filter=bundle_filter)
    result.append('')

    for type in serialized_types:
        if type.webkit_platform != generating_webkit_platform_impl:
            continue
        if not matches_bundle(type, bundle_filter):
            continue
        if type.templates:
            for template in type.templates:
                result.extend(generate_one_impl(type, template, serialized_types))
        else:
            result.extend(generate_one_impl(type, None, serialized_types))
    result.append('} // namespace IPC')
    result.append('')
    result.append('namespace WTF {')
    for type in serialized_types:
        if generating_webkit_platform_impl:
            continue
        if not type.members_are_subclasses:
            continue
        if not matches_bundle(type, bundle_filter):
            continue
        result.append('')
        if type.condition is not None:
            result.append(f'#if {type.condition}')
        result.append(f'template<> bool {type.function_name_for_enum()}<IPC::{type.subclass_enum_name()}>(IPC::EncodedVariantIndex value)')
        result.append('{')
        result.append('IGNORE_WARNINGS_BEGIN("switch-unreachable")')
        result.append(f'    switch (static_cast<IPC::{type.subclass_enum_name()}>(value)) {{')
        for member in type.members:
            if member.condition is not None:
                result.append(f'#if {member.condition}')
            result.append(f'    case IPC::{type.subclass_enum_name()}::{member.name}:')
            if member.condition is not None:
                result.append('#endif')
        result.append('        return true;')
        result.append('    }')
        result.append('IGNORE_WARNINGS_END')
        result.append('    return false;')
        result.append('}')
        if type.condition is not None:
            result.append('#endif')

    for type in serialized_types:
        if generating_webkit_platform_impl:
            continue
        if not matches_bundle(type, bundle_filter):
            continue
        assertions = swift_ipc_identifier_assertions(type)
        if not assertions:
            continue
        result.append('')
        result.append('#if ENABLE(SWIFT_IPC)')
        if type.condition is not None:
            result.append(f'#if {type.condition}')
        result.extend(assertions)
        if type.condition is not None:
            result.append('#endif')
        result.append('#endif')

    for enum in serialized_enums:
        if enum.is_webkit_platform() != generating_webkit_platform_impl:
            continue
        if not matches_bundle(enum, bundle_filter):
            continue
        result.append('')
        if enum.condition is not None:
            result.append(f'#if {enum.condition}')
        result.extend(swift_enum_value_assertions(enum))
        # The header doesn't declare bool or nested enums' validators, but WTF's ArgumentCoder for enums calls them from anywhere.
        result.append(f'template<> {webkit_shared_export(enum)}bool {enum.function_name()}<{enum.namespace_and_name()}>({enum.parameter()} value)')
        result.append('{')
        if enum.is_option_set():
            result.append('    // Empty switch to catch missing values.')
            result.append(f'    switch (static_cast<{enum.namespace_and_name()}>(value.toRaw())) {{')
            for valid_value in enum.valid_values:
                if valid_value.condition is not None:
                    result.append(f'#if {valid_value.condition}')
                result.append(f'    case {enum.namespace_and_name()}::{valid_value.name}:')
                if valid_value.condition is not None:
                    result.append('#endif')
            result.append('        (void)0;')
            result.append('    }')
            result.append('')
            result.append(f'    constexpr {enum.underlying_type} allValidBitsValue = 0')
            for valid_value in enum.valid_values:
                if valid_value.condition is not None:
                    result.append(f'#if {valid_value.condition}')
                result.append(f'        | static_cast<{enum.underlying_type}>({enum.namespace_and_name()}::{valid_value.name})')
                if valid_value.condition is not None:
                    result.append('#endif')
            result.append('        | 0;')
            result.append('    return (value.toRaw() | allValidBitsValue) == allValidBitsValue;')
        else:
            if enum.underlying_type == 'bool':
                result.append('    switch (value) {')
                result.append('    case 0:')
                result.append('    case 1:')
            else:
                result.append(f'    switch (static_cast<{enum.namespace_and_name()}>(value)) {{')
                for valid_value in enum.valid_values:
                    if valid_value.condition is not None:
                        result.append(f'#if {valid_value.condition}')
                    result.append(f'    case {enum.namespace_and_name()}::{valid_value.name}:')
                    if valid_value.condition is not None:
                        result.append('#endif')
            result.append('        return true;')
            result.append('    }')
            result.append('    return false;')
        result.append('}')
        if enum.condition is not None:
            result.append('#endif')
    result.append('')
    result.append('} // namespace WTF')
    result.append('')
    result.append('IGNORE_WARNINGS_END')
    result.append('')
    return '\n'.join(result)


def generate_optional_tuple_type_info(type):
    result = ['                "OptionalTuple<"']
    serialized_members = type.serialized_members()
    found_first_optional_tuple_bit_member = False
    for i in range(len(serialized_members)):
        member = serialized_members[i]
        if member.optional_tuple_bit():
            if member.condition is not None:
                result.append(f'#if {member.condition}')
            result.append(f'                    "{", " if found_first_optional_tuple_bit_member else ""}{member.name}"')
            found_first_optional_tuple_bit_member = True
            if member.condition is not None:
                result.append('#endif')
    result.append('                ">"_s')
    return result


def generate_one_serialized_type_info(type):
    result = []
    if type.condition is not None:
        result.append(f'#if {type.condition}')
    result.append(f'        {{ "{type.name_declaration_for_serialized_type_info()}"_s, {{')
    if type.members_are_subclasses:
        result.append('            { "Variant<"')
        for i in range(len(type.members)):
            member = type.members[i]
            if member.condition is not None:
                result.append(f'#if {member.condition}')
            result.append(f'                "{"" if i == 0 else ", "}{member.namespace}::{member.name}"')
            if member.condition is not None:
                result.append('#endif')
        result.append('            ">"_s, "subclasses"_s }')
        result.append('        } },')
        if type.condition is not None:
            result.append(f'#endif // {type.condition}')
        return result

    if type.cf_type is not None:
        result.append(f'            {{ "{type.namespace_if_not_wtf_and_name()}"_s, "wrapper"_s }}')
        result.append('        } },')
        if type.condition is not None:
            result.append(f'#endif // {type.condition}')
        return result

    if type.is_webkit_secure_coding_type():
        for member in type.dictionary_members:
            if member.condition is not None:
                result.append(f'#if {member.condition}')
            result.append(f'            {{ "{member.dictionary_type()}"_s , "{member.type}"_s }},')
            if member.condition is not None:
                result.append(f'#endif // {member.condition}')
        result.append('        } },')
        result.append(f'        {{ "{type.name}"_s, {{')
        result.append(f'            {{ "{type.namespace_if_not_wtf_and_name()}"_s, "wrapper"_s }}')
        result.append('        } },')
        if type.condition is not None:
            result.append(f'#endif // {type.condition}')
        return result

    serialized_members = type.members_for_serialized_type_info()
    parent_class = type.parent_class
    while parent_class is not None:
        serialized_members = parent_class.members_for_serialized_type_info() + serialized_members
        parent_class = parent_class.parent_class

    optional_tuple_state = None
    for member in serialized_members:
        if member.condition is not None:
            result.append(f'#if {member.condition}')
        if member.optional_tuple_bits():
            result.append('            {')
            result.append('                "OptionalTuple<"')
            optional_tuple_state = 'begin'
        elif member.optional_tuple_bit():
            result.append(f'                    "{"" if optional_tuple_state == "begin" else ", "}{member.type}"')
            optional_tuple_state = 'middle'
        else:
            if optional_tuple_state == 'middle':
                result.append('                ">"_s,')
                result = result + generate_optional_tuple_type_info(type)
                result.append('            },')
                optional_tuple_state = None
            result.append('            {')
            result.append(f'                "{member.type}"_s,')
            result.append(f'                "{member.name}"_s')
            result.append('            },')
            optional_tuple_state = None
        if 'EncodeRequestBody' in member.attributes:
            result.append('            {')
            result.append('                "IPC::FormDataReference"_s,')
            result.append('                "requestBody"_s')
            result.append('            },')
        if member.condition is not None:
            result.append('#endif')
    if optional_tuple_state == 'middle':
        result.append('                ">"_s,')
        result = result + generate_optional_tuple_type_info(type)
        result.append('            },')
    result.append('        } },')
    if type.condition is not None:
        result.append(f'#endif // {type.condition}')
    return result


def output_sorted_headers(sorted_headers):
    result = []
    for header in sorted_headers:
        if header.condition is not None:
            result.append(f'#if {header.condition}')
        result.append(f'#include {header.header}')
        if header.condition is not None:
            result.append('#endif')
    return result


def generate_serialized_type_info(serialized_types, serialized_enums, headers, using_statements, objc_wrapped_types):
    result = []
    result.append(_license_header)
    result.append('#include "config.h"')
    result.append('#include "SerializedTypeInfo.h"')
    result.append('')
    header_set = set()
    for header in headers:
        header_set.add(header)
    header_set.add(ConditionalHeader('"GeneratedWebKitSecureCoding.h"', None))
    result.extend(output_sorted_headers(sorted(header_set)))

    result.append('')
    for using_statement in using_statements:
        if using_statement.condition is not None:
            result.append(f'#if {using_statement.condition}')
        result.append(f'static_assert(std::is_same_v<{using_statement.name},')
        for alias_line in using_statement.alias_lines:
            if '#' in alias_line:
                result.append(f'{alias_line.strip()}')
            else:
                result.append(f'    {alias_line}')
        result.append('>);')
        if using_statement.condition is not None:
            result.append('#endif')

    result.append('')
    result.append('#if ENABLE(IPC_TESTING_API)')
    result.append('')
    result.append('namespace WebKit {')
    result.append('')
    result.append('template<typename E> uint64_t enumValueForIPCTestAPI(E e)')
    result.append('{')
    result.append('    return static_cast<std::make_unsigned_t<std::underlying_type_t<E>>>(e);')
    result.append('}')
    result.append('')
    result.append('Vector<SerializedTypeInfo> allSerializedTypes()')
    result.append('{')
    result.append('    return {')
    for type in serialized_types:
        result.extend(generate_one_serialized_type_info(type))

    for type in objc_wrapped_types:
        if type.condition is not None:
            result.append(f'#if {type.condition}')
        result.append(f'        {{ "{type.ns_type}"_s, {{')
        result.append(f'            {{ "WebKit::{type.wrapper}"_s, "wrapper"_s }}')
        result.append('        } },')
        if type.condition is not None:
            result.append(f'#endif // {type.condition}')
    for using_statement in using_statements:
        if using_statement.condition is not None:
            result.append(f'#if {using_statement.condition}')
        result.append(f'        {{ "{using_statement.name}"_s, {{')
        result.append(f'        {{')
        for line_number in range(len(using_statement.alias_lines)):
            alias_line = using_statement.alias_lines[line_number]
            if '#' in alias_line:
                result.append(f'{alias_line.strip()}')
            else:
                underscore_s_after_last_line = '_s' if line_number is len(using_statement.alias_lines) - 1 else ''
                extra_space_after_comma = ' ' if alias_line.endswith(',') else ''
                result.append(f'            "{alias_line.strip()}{extra_space_after_comma}"{underscore_s_after_last_line}')
        result.append(f'            , "alias"_s }}')
        result.append('        } },')
        if using_statement.condition is not None:
            result.append('#endif')
    result.append('    };')
    result.append('}')
    result.append('')
    result.append('Vector<SerializedEnumInfo> allSerializedEnums()')
    result.append('{')
    result.append('    return {')
    for enum in serialized_enums:
        if enum.condition is not None:
            result.append(f'#if {enum.condition}')
        result.append(f'        {{ "{enum.namespace_and_name()}"_s, sizeof({enum.namespace_and_name()}), {"true" if enum.is_option_set() else "false"}, {{')
        # Generate valueMap with both values and names
        if enum.underlying_type == 'bool':
            result.append('            { 0, "false"_s },')
            result.append('            { 1, "true"_s }')
        else:
            for valid_value in enum.valid_values:
                if valid_value.condition is not None:
                    result.append(f'#if {valid_value.condition}')
                result.append(f'            {{ enumValueForIPCTestAPI({enum.namespace_and_name()}::{valid_value.name}), "{valid_value.name}"_s }},')
                if valid_value.condition is not None:
                    result.append('#endif')
        result.append('        } },')
        if enum.condition is not None:
            result.append('#endif')
    result.append('    };')
    result.append('}')
    result.append('')
    result.append('} // namespace WebKit')
    result.append('')
    result.append('#endif // ENABLE(IPC_TESTING_API)')
    result.append('')
    return '\n'.join(result)


class ConditionStackEntry(object):
    def __init__(self, expression):
        self._base_expression = expression
        self.should_negate = False

    @property
    def expression(self):
        return self._base_expression if not self.should_negate else f'!({self._base_expression})'


def generate_condition_expression(condition_stack):
    if not condition_stack:
        return None

    full_condition_expression = condition_stack[0].expression
    if len(condition_stack) == 1:
        return full_condition_expression

    for condition in condition_stack[1:]:
        condition_expression = condition.expression
        full_condition_expression = f'({full_condition_expression}) && ({condition_expression})'

    return full_condition_expression


def template_is_swift_ipc(attributes, line, condition):
    names = [name.strip() for name in attributes.split(',')] if attributes else []
    for name in names:
        if name != 'SwiftIPC':
            raise Exception(f'Invalid attribute ({name}) found on template: {line}')
    # A template keeps no condition of its own, so its identifier would have its class's condition instead.
    if names and condition is not None:
        raise Exception(f'[SwiftIPC] cannot mark a template: line under a condition: {line}')
    return bool(names)


def parse_serialized_types(file):
    serialized_types = []
    serialized_enums = []
    using_statements = []
    objc_wrapped_types = []
    additional_forward_declarations = []
    headers = []

    attributes = None
    namespace = None
    name = None
    members = []
    dictionary_members = []
    type_condition = None
    member_condition = None
    type_condition_stack = []
    member_condition_stack = []
    struct_or_class = None
    cf_type = None
    underlying_type = None
    parent_class_name = None
    metadata = None
    templates = []

    file_lines = []
    for line in file:
        file_lines.append(line.strip())

    for line_number in range(len(file_lines)):
        line = file_lines[line_number]
        if line.startswith('#'):
            if line == '#else':
                if name is None:
                    if type_condition_stack:
                        type_condition_stack[-1].should_negate = True
                else:
                    if member_condition_stack:
                        member_condition_stack[-1].should_negate = True
            elif line.startswith('#if '):
                condition_expression = line[4:]
                if name is None:
                    type_condition_stack.append(ConditionStackEntry(expression=condition_expression))
                else:
                    member_condition_stack.append(ConditionStackEntry(expression=condition_expression))
            elif line.startswith('#endif'):
                if name is None:
                    if type_condition_stack:
                        type_condition_stack.pop()
                else:
                    if member_condition_stack:
                        member_condition_stack.pop()
            type_condition = generate_condition_expression(type_condition_stack)
            member_condition = generate_condition_expression(member_condition_stack)
            continue
        if line.startswith('}'):
            if underlying_type is not None:
                serialized_enums.append(SerializedEnum(namespace, name, underlying_type, members, type_condition, attributes))
            else:
                type = SerializedType(struct_or_class, cf_type, namespace, name, parent_class_name, members, dictionary_members, type_condition, attributes, templates, metadata)
                serialized_types.append(type)
                if namespace is not None and (attributes is None or ('CustomHeader' not in attributes and 'Nested' not in attributes)):
                    if namespace == 'WebKit' or namespace == 'WebKit::WebPushD':
                        headers.append(ConditionalHeader(f'"{name}.h"', type_condition))
                    elif namespace == 'WTF':
                        headers.append(ConditionalHeader(f'<wtf/{name}.h>', type_condition))
                    elif namespace == 'WebKit::WebGPU':
                        headers.append(ConditionalHeader(f'"WebGPU{name}.h"', type_condition))
                    else:
                        headers.append(ConditionalHeader(f'<{namespace}/{name}.h>', type_condition))
            attributes = None
            namespace = None
            name = None
            members = []
            dictionary_members = []
            member_condition = None
            struct_or_class = None
            cf_type = None
            underlying_type = None
            parent_class_name = None
            metadata = None
            templates = []
            continue

        match = re.search(r'^headers?: (.*)', line)
        if match:
            for header in match.group(1).split():
                headers.append(ConditionalHeader(header, type_condition))
            continue
        match = re.search(r'^(?:\[(.*)\] )?template: (enum class) (.*)::(.*) : (.*)', line)
        if match:
            template_attributes, template_type, template_namespace, template_name, enum_storage = match.groups()
            templates.append(Template(template_type, template_namespace, template_name, enum_storage, template_is_swift_ipc(template_attributes, line, type_condition)))
            continue
        match = re.search(r'^(?:\[(.*)\] )?template: (struct|class|enum class) (.*)::(.*)', line)
        if match:
            template_attributes, template_type, template_namespace, template_name = match.groups()
            templates.append(Template(template_type, template_namespace, template_name, None, template_is_swift_ipc(template_attributes, line, type_condition)))
            continue
        match = re.search(r'webkit_platform_headers?: (.*)', line)
        if match:
            for header in match.group(1).split():
                headers.append(ConditionalHeader(header, type_condition, True))
            continue
        match = re.search(r'secure_coding_headers?: (.*)', line)
        if match:
            for header in match.group(1).split():
                headers.append(ConditionalHeader(header, type_condition, False, True))
            continue


        match = re.search(r'(.*)enum class (.*)::(.*) : (.*) {', line)
        if match:
            attributes, namespace, name, underlying_type = match.groups()
            # Only the Swift form of a bool enum class needs the names of its values; [SwiftIPC] refuses bool enums with its own error.
            assert underlying_type != 'bool' or {'Swift', 'SwiftIPC'} & set(attribute_list(attributes))
            continue
        match = re.search(r'(.*)enum class (.*)::(.*) : bool', line)
        if match:
            serialized_enums.append(SerializedEnum(match.groups()[1], match.groups()[2], 'bool', [], type_condition, match.groups()[0]))
            continue
        match = re.search(r'(.*)enum class (.*) : (.*) {', line)
        if match:
            attributes, name, underlying_type = match.groups()
            assert underlying_type != 'bool' or {'Swift', 'SwiftIPC'} & set(attribute_list(attributes))
            continue

        match = re.search(r'\[(.*)\] (struct|class|alias) (.*)::(.*) : (.*) {', line)
        if match:
            attributes, struct_or_class, namespace, name, parent_class_name = match.groups()
            continue
        match = re.search(r'(struct|class|alias) (.*)::(.*) : (.*) {', line)
        if match:
            struct_or_class, namespace, name, parent_class_name = match.groups()
            continue
        match = re.search(r'\[(.*)\] (struct|class|alias) (.*)::((?:.*)<(?:.*)>) {', line)
        if match:
            attributes, struct_or_class, namespace, name = match.groups()
            continue
        match = re.search(r'\[(.*)\] (struct|class|alias) (.*)::([^\s]*) {', line)
        if match:
            attributes, struct_or_class, namespace, name = match.groups()
            continue
        match = re.search(r'\[(.*)\] (struct|class) (.*)::(.*)\s+(.*) {', line)
        if match:
            attributes, struct_or_class, namespace, name, metadata = match.groups()
            continue
        match = re.search(r'(struct|class|alias) (.*)::(.*) {', line)
        if match:
            struct_or_class, namespace, name = match.groups()
            continue
        match = re.search(r'\[(.*)\] (struct|class|alias|webkit_secure_coding) (.*) {', line)
        if match:
            attributes, struct_or_class, name = match.groups()
            continue
        match = re.search(r'(struct|class|alias|webkit_secure_coding) (.*) {', line)
        if match:
            struct_or_class, name = match.groups()
            continue
        match = re.search(r'\[(.*)\] (.*)Ref wrapped by (.*)::(.*) {', line)
        if match:
            attributes, cf_type, namespace, name = match.groups()
            continue
        match = re.search(r'(.*)Ref wrapped by (.*)::(.*) {', line)
        if match:
            cf_type, namespace, name = match.groups()
            continue
        match = re.search(r'(.*) wrapped by (.*)', line)
        if match:
            objc_wrapped_type, objc_wrapper = match.groups()
            if 'Swift' in attribute_list(objc_wrapped_type):
                raise Exception(f'[Swift] is not supported on wrapped types: {line}')
            if 'SwiftIPC' in attribute_list(objc_wrapped_type):
                raise Exception(f'[SwiftIPC] is not supported on wrapped types: {line}')
            objc_wrapped_types.append(ObjCWrappedType(objc_wrapped_type, objc_wrapper, type_condition))
            continue
        match = re.search(r'additional_forward_declaration: (.*)', line)
        if match:
            declaration = match.groups()[0]
            additional_forward_declarations.append(ConditionalForwardDeclaration(declaration, type_condition))
            continue
        match = re.search(r'(\[.*\] )?using (.*) = Variant<$', line)
        if match:
            line_number = line_number + 1
            alias_lines = ['Variant<']
            while not file_lines[line_number].startswith('>'):
                alias_lines.append('    ' + file_lines[line_number])
                line_number = line_number + 1
            alias_lines.append('>')
            using_statements.append(UsingStatement(match.groups()[1], alias_lines, type_condition, match.groups()[0]))
            continue
        match = re.search(r'(\[.*\] )?using (.*) = ([^;]*)', line)
        if match:
            using_statements.append(UsingStatement(match.groups()[1], [match.groups()[2]], type_condition, match.groups()[0]))
            continue
        if underlying_type is not None:
            members.append(EnumMember(line.strip(' ,'), member_condition))
            continue
        elif metadata == 'subclasses':
            match = re.search(r'(.*)::(.*)', line.strip(' ,'))
            if match:
                subclass_namespace, subclass_name = match.groups()
                subclass_member = MemberVariable("subclass", subclass_name, member_condition, [], namespace=subclass_namespace, is_subclass=True)
                members.append(subclass_member)
            continue

        if struct_or_class == 'webkit_secure_coding':
            match = re.search(r'\[(.*)\] (.*): ([^;]*)', line)
        else:
            match = re.search(r'\[(.*)\] (.*) ([^;]*)', line)
        if match:
            member_attributes_s, member_type, member_name = match.groups()
            member_attributes = []
            match = re.search(r"((, |^)+(Validator='.*?'))(, |$)?", member_attributes_s)
            if match:
                complete, _, validator, _ = match.groups()
                member_attributes.append(validator)
                member_attributes_s = member_attributes_s.replace(complete, "")
            member_attributes += [member_attribute.strip() for member_attribute in member_attributes_s.split(",")]
            if struct_or_class == 'webkit_secure_coding':
                dictionary_members.append(MemberVariable(member_type, member_name, member_condition, member_attributes))
            else:
                members.append(MemberVariable(member_type, member_name, member_condition, member_attributes))
        else:
            if struct_or_class == 'webkit_secure_coding':
                match = re.search(r'(.*): ([^;]*)', line)
            else:
                match = re.search(r'(.*) ([^;]*)', line)
            if match:
                member_type, member_name = match.groups()
                if struct_or_class == 'webkit_secure_coding':
                    dictionary_members.append(MemberVariable(member_type, member_name, member_condition, []))
                else:
                    members.append(MemberVariable(member_type, member_name, member_condition, []))
    return [serialized_types, serialized_enums, headers, using_statements, additional_forward_declarations, objc_wrapped_types]


def generate_webkit_secure_coding_impl(serialized_types, headers):
    result = []
    result.append(_license_header)
    result.append('#include "config.h"')
    result.append('#include "GeneratedWebKitSecureCoding.h"')
    result.append('')

    header_set = set()
    header_set.add(ConditionalHeader('"ArgumentCodersCocoa.h"', None))
    for header in headers:
        if header.secure_coding:
            header_set.add(header)
    result.extend(output_sorted_headers(sorted(header_set)))

    result.append('')
    result.append('namespace WebKit {')
    result.append('')
    result.append('static RetainPtr<NSDictionary> dictionaryForWebKitSecureCodingTypeFromWKKeyedCoder(id object)')
    result.append('{')
    result.append('    auto archiver = adoptNS([WKKeyedCoder new]);')
    result.append('    [object encodeWithCoder:archiver.get()];')
    result.append('    return [archiver accumulatedDictionary];')
    result.append('}')
    result.append('')
    result.append('[[maybe_unused]] static RetainPtr<NSDictionary> dictionaryForWebKitSecureCodingType(id object)')
    result.append('{')
    result.append('    if (WebKit::conformsToWebKitSecureCoding(object))')
    result.append('        return [object _webKitPropertyListData];')
    result.append('')
    result.append('    return dictionaryForWebKitSecureCodingTypeFromWKKeyedCoder(object);')
    result.append('}')
    result.append('')

    helper_definitions = {
        'dictionaryFromVector': [
            'template<typename T> RetainPtr<NSDictionary> dictionaryFromVector(const Vector<std::pair<String, RetainPtr<T>>>& vector)',
            '{',
            '    NSMutableDictionary *dictionary = [NSMutableDictionary dictionaryWithCapacity:vector.size()];',
            '    for (auto& pair : vector)',
            '        dictionary[pair.first] = pair.second;',
            '    return dictionary;',
            '}',
        ],
        'dictionaryFromOptionalVector': [
            'template<typename T> RetainPtr<NSDictionary> dictionaryFromOptionalVector(const std::optional<Vector<std::pair<String, RetainPtr<T>>>>& vector)',
            '{',
            '    if (!vector)',
            '        return nil;',
            '    return dictionaryFromVector<T>(*vector);',
            '}',
        ],
        'vectorFromDictionary': [
            'template<typename T> Vector<std::pair<String, RetainPtr<T>>> vectorFromDictionary(NSDictionary *dictionary)',
            '{',
            '    if (![dictionary isKindOfClass:NSDictionary.class])',
            '        return { };',
            '    __block Vector<std::pair<String, RetainPtr<T>>> result;',
            '    [dictionary enumerateKeysAndObjectsUsingBlock:^(id key, id value, BOOL*){',
            '        if ([key isKindOfClass:NSString.class] && [value isKindOfClass:IPC::getClass<T>()])',
            '            result.append((NSString *)key, (T)value);',
            '    }];',
            '    return result;',
            '}',
        ],
        'optionalVectorFromDictionary': [
            'template<typename T> std::optional<Vector<std::pair<String, RetainPtr<T>>>> optionalVectorFromDictionary(NSDictionary *dictionary)',
            '{',
            '    if (![dictionary isKindOfClass:NSDictionary.class])',
            '        return std::nullopt;',
            '    return vectorFromDictionary<T>(dictionary);',
            '}',
        ],
        'arrayFromVector': [
            'template<typename T> RetainPtr<NSArray> arrayFromVector(const Vector<RetainPtr<T>>& vector)',
            '{',
            '    return createNSArray(vector, [] (auto& t) {',
            '        return t.get();',
            '    });',
            '}',
        ],
        'arrayFromOptionalVector': [
            'template<typename T> RetainPtr<NSArray> arrayFromOptionalVector(const std::optional<Vector<RetainPtr<T>>>& vector)',
            '{',
            '    if (!vector)',
            '        return nil;',
            '    return arrayFromVector<T>(*vector);',
            '}',
        ],
        'vectorFromArray': [
            'template<typename T> Vector<RetainPtr<T>> vectorFromArray(NSArray *array)',
            '{',
            '    if (![array isKindOfClass:NSArray.class])',
            '        return { };',
            '    Vector<RetainPtr<T>> result;',
            '    for (id element in array) {',
            # FIXME: isKindOfClass call can cause a static analysis false positive (https://github.com/llvm/llvm-project/issues/162979).
            '        SUPPRESS_UNRETAINED_ARG if ([element isKindOfClass:retainPtr(IPC::getClass<T>()).get()])',
            '            result.append((T *)element);',
            '    }',
            '    return result;',
            '}',
        ],
        'optionalVectorFromArray': [
            'template<typename T> std::optional<Vector<RetainPtr<T>>> optionalVectorFromArray(NSArray *array)',
            '{',
            '    if (![array isKindOfClass:NSArray.class])',
            '        return std::nullopt;',
            '    return vectorFromArray<T>(array);',
            '}',
        ],
    }

    # Only emit the helpers that are used, guarded by the conditions of the types using them, to avoid -Wunused-template.
    helper_conditions = {}

    def add_helpers(condition, *helpers):
        for helper in helpers:
            conditions = helper_conditions.setdefault(helper, [])
            if condition not in conditions:
                conditions.append(condition)

    for type in serialized_types:
        if not type.is_webkit_secure_coding_type():
            continue
        for member in type.dictionary_members:
            if member.dictionary_contents() is not None:
                if member.value_is_optional():
                    add_helpers(type.condition, 'dictionaryFromOptionalVector', 'dictionaryFromVector', 'optionalVectorFromDictionary', 'vectorFromDictionary')
                else:
                    add_helpers(type.condition, 'dictionaryFromVector', 'vectorFromDictionary')
            if member.array_contents() is not None:
                if member.value_is_optional():
                    add_helpers(type.condition, 'arrayFromOptionalVector', 'arrayFromVector', 'optionalVectorFromArray', 'vectorFromArray')
                else:
                    add_helpers(type.condition, 'arrayFromVector', 'vectorFromArray')

    for helper, definition in helper_definitions.items():
        if helper not in helper_conditions:
            continue
        conditions = helper_conditions[helper]
        if None in conditions:
            condition = None
        elif len(conditions) == 1:
            condition = conditions[0]
        else:
            condition = ' || '.join(f'({c})' for c in conditions)
        if condition is not None:
            result.append(f'#if {condition}')
        result.extend(definition)
        if condition is not None:
            result.append(f'#endif // {condition}')
        result.append('')

    for type in serialized_types:
        if not type.is_webkit_secure_coding_type():
            continue
        if type.condition is not None:
            result.append(f'#if {type.condition}')

        result.append(f'{type.cpp_struct_or_class_name()}::{type.cpp_struct_or_class_name()}(')
        for i in range(len(type.dictionary_members)):
            member = type.dictionary_members[i]
            result.append(f'    {member.dictionary_type()}&& {member.type}{"," if i < len(type.dictionary_members) - 1 else ""}')
        result.append(')')
        for i in range(len(type.dictionary_members)):
            member = type.dictionary_members[i]
            result.append(f'    {":" if i == 0 else ","} m_{member.type}(WTF::move({member.type}))')
        result.append('{')
        result.append('}')
        result.append('')
        result.append(f'{type.cpp_struct_or_class_name()}::{type.cpp_struct_or_class_name()}({type.name} *object)')
        result.append('{')
        useWKKeyedCoderOnly = type.support_wkkeyedcoder and type.custom_secure_coding_class is None
        if useWKKeyedCoderOnly:
            result.append('    auto dictionary = dictionaryForWebKitSecureCodingTypeFromWKKeyedCoder(object);')
        else:
            result.append('    auto dictionary = dictionaryForWebKitSecureCodingType(object);')
        for member in type.dictionary_members:
            if member.has_container_contents():
                if member.value_is_optional():
                    if member.dictionary_contents() is not None:
                        result.append(f'    m_{member.type} = optionalVectorFromDictionary<{member.dictionary_contents()}>(({member.ns_type_pointer()})retainPtr([dictionary objectForKey:@"{member.type}"]).get());')
                    if member.array_contents() is not None:
                        result.append(f'    m_{member.type} = optionalVectorFromArray<{member.array_contents()}>(({member.ns_type_pointer()})retainPtr([dictionary objectForKey:@"{member.type}"]).get());')
                else:
                    if member.dictionary_contents() is not None:
                        result.append(f'    m_{member.type} = vectorFromDictionary<{member.dictionary_contents()}>(({member.ns_type_pointer()})retainPtr([dictionary objectForKey:@"{member.type}"]).get());')
                    if member.array_contents() is not None:
                        result.append(f'    m_{member.type} = vectorFromArray<{member.array_contents()}>(({member.ns_type_pointer()})retainPtr([dictionary objectForKey:@"{member.type}"]).get());')
            else:
                result.append(f'    m_{member.type} = ({member.ns_type_pointer()})[dictionary objectForKey:@"{member.type}"];')
                # FIXME: isKindOfClass call from type_check() can cause a static analysis false positive (https://github.com/llvm/llvm-project/issues/162979).
                result.append(f'    SUPPRESS_UNRETAINED_ARG if (!{member.type_check()})')
                result.append(f'        m_{member.type} = nullptr;')
                # FIXME: We ought to be able to ASSERT_NOT_REACHED() here once all the question marks are in the right places.
                result.append('')
        result.append('}')
        result.append('')
        result.append(f'RetainPtr<id> {type.cpp_struct_or_class_name()}::toID() const')
        result.append('{')
        result.append(f'    auto propertyList = [NSMutableDictionary dictionaryWithCapacity:{str(len(type.dictionary_members))}];')
        for member in type.dictionary_members:
            if not member.has_container_contents():
                result.append(f'    if (m_{member.type})')
                result.append(f'        propertyList[@"{member.type}"] = {member.id_cast()}m_{member.type}.get();')
        for member in type.dictionary_members:
            if member.value_is_optional():
                if member.dictionary_contents() is not None:
                    result.append(f'    if (auto dictionary = dictionaryFromOptionalVector(m_{member.type}))')
                    result.append(f'        propertyList[@"{member.type}"] = dictionary.get();')
                if member.array_contents() is not None:
                    result.append(f'    if (auto array = arrayFromOptionalVector(m_{member.type}))')
                    result.append(f'        propertyList[@"{member.type}"] = array.get();')
            else:
                if member.dictionary_contents() is not None:
                    result.append(f'    propertyList[@"{member.type}"] = dictionaryFromVector(m_{member.type}).get();')
                if member.array_contents() is not None:
                    result.append(f'    propertyList[@"{member.type}"] = arrayFromVector(m_{member.type}).get();')
        type_name = type.name
        if type.custom_secure_coding_class is not None:
            type_name = type.custom_secure_coding_class
        if not type.support_wkkeyedcoder:
            result.append(f'    RELEASE_ASSERT([{type_name} instancesRespondToSelector:@selector(_initWithWebKitPropertyListData:)]);')
        if not useWKKeyedCoderOnly:
            result.append(f'    if ([{type_name} instancesRespondToSelector:@selector(_initWithWebKitPropertyListData:)])')
            result.append(f'        return adoptNS([[{type_name} alloc] _initWithWebKitPropertyListData:propertyList]);')
        result.append('')
        result.append('    auto unarchiver = adoptNS([[WKKeyedCoder alloc] initWithDictionary:propertyList]);')
        result.append(f'    return adoptNS([[{type_name} alloc] initWithCoder:unarchiver.get()]);')
        result.append('}')

        if type.condition is not None:
            result.append(f'#endif // {type.condition}')
        result.append('')
    result.append('} // namespace WebKit')
    result.append('')
    return '\n'.join(result)


def generate_webkit_secure_coding_header(serialized_types):
    result = []
    result.append(_license_header)
    result.append('#pragma once')
    result.append('')
    result.append('#if PLATFORM(COCOA)')
    result.append('#include "CoreIPCTypes.h"')
    result.append('#include <wtf/cocoa/VectorCocoa.h>')
    result.append('')

    for type in serialized_types:
        if not type.is_webkit_secure_coding_type():
            continue
        if type.condition is not None:
            result.append(f'#if {type.condition}')
        result.append(f'OBJC_CLASS {type.name};')
        if type.condition is not None:
            result.append('#endif')

    result.append('')
    result.append('namespace WebKit {')
    for type in serialized_types:
        if not type.is_webkit_secure_coding_type():
            continue
        result.append('')
        if type.condition is not None:
            result.append(f'#if {type.condition}')
        result.append(f'class {type.cpp_struct_or_class_name()} {{')
        result.append('public:')
        result.append(f'    {type.cpp_struct_or_class_name()}({type.name} *);')
        result.append(f'    {type.cpp_struct_or_class_name()}(const RetainPtr<{type.name}>& object)')
        result.append(f'        : {type.cpp_struct_or_class_name()}(object.get()) {{ }}')
        result.append('')
        result.append('    RetainPtr<id> toID() const;')
        result.append('')
        result.append('private:')
        result.append(f'    friend struct IPC::ArgumentCoder<{type.cpp_struct_or_class_name()}>;')
        result.append('')
        result.append(f'    {type.cpp_struct_or_class_name()}(')
        for i in range(len(type.dictionary_members)):
            member = type.dictionary_members[i]
            result.append(f'        {member.dictionary_type()}&&{"," if i < len(type.dictionary_members) - 1 else ""}')
        result.append('    );')
        result.append('')
        for member in type.dictionary_members:
            result.append(f'    {member.dictionary_type()} m_{member.type};')
        result.append('};')
        if type.condition is not None:
            result.append('#endif')
    result.append('')
    result.append('} // namespace WebKit')
    result.append('')
    result.append('#endif // PLATFORM(COCOA)')
    result.append('')
    return '\n'.join(result)


SWIFT_FILE_CONDITION = 'ENABLE_BACK_FORWARD_LIST_SWIFT || (ENABLE_IPC_TESTING_API && ENABLE_IPC_TESTING_SWIFT)'
SWIFT_IPC_CXX_NAMES = f'{swift_types.SWIFT_IPC_CODERS_NAMESPACE}.{swift_types.SWIFT_CXX_NAMES}'

_OBJECT_IDENTIFIER_TEMPLATES = frozenset(['ObjectIdentifier', 'AtomicObjectIdentifier'])

_SWIFT_KEYWORDS = frozenset([
    'Any', 'Self', 'as', 'associatedtype', 'await', 'break', 'case', 'catch', 'class', 'continue', 'default', 'defer', 'deinit',
    'do', 'else', 'enum', 'extension', 'fallthrough', 'false', 'fileprivate', 'for', 'func', 'guard', 'if', 'import', 'in', 'init',
    'inout', 'internal', 'is', 'let', 'nil', 'operator', 'precedencegroup', 'private', 'protocol', 'public', 'repeat', 'rethrows',
    'return', 'self', 'static', 'struct', 'subscript', 'super', 'switch', 'throw', 'throws', 'true', 'try', 'typealias', 'var',
    'where', 'while',
])

# Attributes that do not change how a type is encoded, so can be used on types marked [Swift].
_SWIFT_COMPATIBLE_TYPE_ATTRIBUTES = frozenset([
    'AdditionalEncoder', 'ConstructSubclass', 'CustomHeader', 'DebugDecodingFailure', 'DisableMissingMemberCheck',
    'LegacyPopulateFromEmptyConstructor', 'Nested', 'RValue', 'RefCounted', 'Swift', 'WebKitPlatform', 'Wrapper',
])
_SWIFT_COMPATIBLE_ENUM_ATTRIBUTES = frozenset(['AdditionalEncoder', 'CustomHeader', 'Nested', 'OptionSet', 'Swift', 'WebKitPlatform'])
_SWIFT_COMPATIBLE_MEMBER_ATTRIBUTES = frozenset(['BitField', 'Const', 'NotSerialized'])
# The same for [SwiftIPC], less those whose Swift IPC forms are not supported yet.
_SWIFT_IPC_COMPATIBLE_TYPE_ATTRIBUTES = (_SWIFT_COMPATIBLE_TYPE_ATTRIBUTES - {'RefCounted', 'Swift'}) | {'SwiftIPC'}
_SWIFT_IPC_COMPATIBLE_ENUM_ATTRIBUTES = (_SWIFT_COMPATIBLE_ENUM_ATTRIBUTES - {'OptionSet', 'Swift'}) | {'SwiftIPC'}

# Types that generated Swift names without qualification, so must not be shadowed by a type in IPCTypes.
_SWIFT_RESERVED_TYPE_NAMES = frozenset([
    'Array', 'Bool', 'Double', 'Equatable', 'Float', 'Hashable', 'IPC', 'IPCCoder', 'IPCCoding', 'IPCDecodingError', 'IPCIdentifier', 'IPCObjectIdentifier', 'IPCObjectIdentifierValue',
    'IPCTypes', 'Int16', 'Int32', 'Int64', 'Int8', 'OptionSet', 'Optional', 'Sendable', 'String', 'UInt', 'UInt16', 'UInt32', 'UInt64', 'UInt8', swift_types.SWIFT_WTF_NAMESPACE,
])

# Names that Swift does not allow for a member, even in backticks.
_SWIFT_DISALLOWED_MEMBER_NAMES = frozenset(['Any', 'Protocol', 'Self', 'Type'])

# What a member's local in the decoding function of a type marked [SwiftIPC] would hide from the lines after it.
_SWIFT_IPC_DECODING_FUNCTION_NAMES = {
    'decoder': "the decoding function's parameter",
    swift_types.SWIFT_IPC_CODERS_NAMESPACE: f'the namespace {swift_types.SWIFT_IPC_CODERS_NAMESPACE}',
    swift_types.SWIFT_TYPES_NAMESPACE: f'the namespace {swift_types.SWIFT_TYPES_NAMESPACE}',
}


class SwiftTypeName(object):
    # kind is 'struct', 'ref_counted', 'enum', 'option_set', 'variant' or 'identifier', or for [SwiftIPC] 'ipc_struct', 'ipc_enum' or 'ipc_identifier'.
    def __init__(self, cpp_name, kind):
        self.cpp_name = cpp_name
        self.kind = kind

    def is_swift_ipc(self):
        return self.kind.startswith('ipc_')


class SwiftCxxName(object):
    def __init__(self, name, swift_name, condition):
        self.name = name
        self.swift_name = swift_name
        self.condition = condition


class SwiftMember(object):
    def __init__(self, name, type, coder, index=None):
        self.name = name
        self.type = type
        self.coder = coder
        self.index = index


def swift_identifier(name):
    return f'`{name}`' if name in _SWIFT_KEYWORDS else name


def swift_lower_camel_case(name):
    uppercase = re.match(r'[A-Z]*', name).group(0)
    if len(uppercase) == len(name):
        return name.lower()
    if len(uppercase) > 1 and name[len(uppercase)].islower():
        uppercase = uppercase[:-1]
    return uppercase.lower() + name[len(uppercase):]


def swift_condition(condition, context):
    if condition is None:
        return None
    try:
        return swift_types.swift_condition(condition)
    except swift_types.UnmappableSwiftCondition as error:
        raise Exception(f'{context}: {error}')


def swift_qualified_name(name):
    return f'{swift_types.SWIFT_TYPES_NAMESPACE}.{name}'


def swift_described_types(serialized_types, serialized_enums, using_statements):
    described_types = set(type.namespace_and_name().removeprefix('::') for type in serialized_types)
    described_types.update(enum.namespace_and_name().removeprefix('::') for enum in serialized_enums)
    described_types.update(using_statement.name.removeprefix('::') for using_statement in using_statements)
    return described_types


def is_object_identifier(type):
    return type.namespace == 'WTF' and type.name in _OBJECT_IDENTIFIER_TEMPLATES


def object_identifier_name(template):
    """(Swift identifier type, C++ identifier type) of an identifier whose tag type is named like FrameIdentifierType,
    or (None, None)."""
    if not template.name.endswith('Type') or template.name == 'Type':
        return None, None
    identifier = template.name.removesuffix('Type')
    return identifier, f"{template.namespace.removeprefix('::')}::{identifier}"


def swift_identifiers(serialized_types, serialized_enums, using_statements):
    """(Swift identifier type, C++ identifier type) for each ObjectIdentifier and AtomicObjectIdentifier with a
    template: argument named like FrameIdentifierType, unless the identifier's name is described as another type,
    like the ProcessQualified alias WebCore::NavigationIdentifier, or a template: line of its tag type is marked
    [SwiftIPC], which gives it the Swift IPC form instead."""
    described_types = swift_described_types(serialized_types, serialized_enums, using_statements)
    identifier_types = [type for type in serialized_types if is_object_identifier(type)]
    marked = set(object_identifier_name(template)[1] for type in identifier_types for template in type.templates if template.swift_ipc)
    result = []
    for type in identifier_types:
        for template in type.templates:
            identifier, cpp_identifier = object_identifier_name(template)
            if identifier is None or cpp_identifier in described_types or cpp_identifier in marked:
                continue
            result.append((identifier, cpp_identifier))
    return result


SWIFT_IPC_IDENTIFIER_VALIDATOR = "Validator='WTF::ObjectIdentifierGenericBase::isValidIdentifier(*toUInt64)'"


def swift_ipc_identifiers(serialized_types, serialized_enums, using_statements):
    """(Swift identifier type, C++ identifier type, condition) for each identifier whose tag type's template: line is
    marked [SwiftIPC], once each."""
    described_types = swift_described_types(serialized_types, serialized_enums, using_statements)
    result = []
    for type in serialized_types:
        for template in type.templates:
            if not template.swift_ipc:
                continue
            context = f'[SwiftIPC] {type.namespace_and_name()}<{template.specialization()}>'
            if not is_object_identifier(type):
                raise Exception(f'{context}: only the tag types of WTF::ObjectIdentifier and WTF::AtomicObjectIdentifier can be marked [SwiftIPC] on a template: line.')
            identifier, cpp_identifier = object_identifier_name(template)
            if identifier is None:
                raise Exception(f'{context}: its tag type must be named like FrameIdentifierType, because the Swift form of the identifier is named after it.')
            check_swift_ipc_cxx_name(cpp_identifier, context)
            if cpp_identifier in described_types:
                raise Exception(f'{context}: {cpp_identifier} is described as another type in a .serialization.in file, so it is not this identifier.')
            if [(member.type, member.name) for member in type.serialized_members()] != [('uint64_t', 'toUInt64()')]:
                raise Exception(f'{context}: {type.namespace_and_name()} must be described as its uint64_t toUInt64(), which is how {swift_types.SWIFT_IPC_CODERS_NAMESPACE}.Identifier encodes it.')
            if [attribute for attribute in type.serialized_members()[0].attributes if attribute] != [SWIFT_IPC_IDENTIFIER_VALIDATOR]:
                raise Exception(f'{context}: {type.namespace_and_name()} must validate its toUInt64() with only [{SWIFT_IPC_IDENTIFIER_VALIDATOR}], the one check that {swift_types.SWIFT_IPC_CODERS_NAMESPACE}.Identifier makes when it decodes.')
            if all(existing_cpp_identifier != cpp_identifier for _, existing_cpp_identifier, _ in result):
                result.append((identifier, cpp_identifier, type.condition))
    return result


def swift_type_names(serialized_types, serialized_enums, using_statements):
    """The C++ type of each name in IPCTypes, which the Swift forms of [Swift] and [SwiftIPC] share."""
    names = {}
    descriptions = [type.namespace_and_name() for type in serialized_types]
    descriptions += [enum.namespace_and_name() for enum in serialized_enums]
    descriptions += [using_statement.name for using_statement in using_statements]
    descriptions = [description.removeprefix('::') for description in descriptions]

    def add(swift_name, cpp_name, kind):
        cpp_name = cpp_name.removeprefix('::')
        if swift_name in _SWIFT_RESERVED_TYPE_NAMES:
            raise Exception(f'{cpp_name} cannot have a Swift form, because {swift_qualified_name(swift_name)} would hide the Swift type {swift_name}.')
        if swift_name in _SWIFT_DISALLOWED_MEMBER_NAMES:
            raise Exception(f'{cpp_name} cannot have a Swift form, because Swift does not allow a type named {swift_name}.')
        if swift_name == swift_types.SWIFT_CXX_NAMES:
            raise Exception(f'{cpp_name} cannot have a Swift form, because {swift_qualified_name(swift_name)} is the generated index of Swift forms by C++ name.')
        if kind not in ['identifier', 'ipc_identifier'] and descriptions.count(cpp_name) > 1:
            attribute = 'SwiftIPC' if kind.startswith('ipc_') else 'Swift'
            raise Exception(f'{cpp_name} cannot be marked [{attribute}] and be described more than once, because Swift does not see every macro that C++ does, so could choose a different description from the one C++ encodes.')
        existing = names.get(swift_name)
        if existing is not None:
            # An identifier can be listed more than once, and is always encoded the same way.
            if existing.cpp_name == cpp_name and existing.kind == kind == 'identifier':
                return
            raise Exception(f'{existing.cpp_name} and {cpp_name} would both be {swift_qualified_name(swift_name)} in Swift.')
        names[swift_name] = SwiftTypeName(cpp_name, kind)

    def check_not_marked_both(swift_name, cpp_name, swift, swift_ipc):
        if swift and swift_ipc:
            raise Exception(f'{cpp_name.removeprefix("::")} cannot be marked both [Swift] and [SwiftIPC], because each would give it a different Swift form named {swift_qualified_name(swift_name)}.')

    for swift_identifier_name, cpp_identifier in swift_identifiers(serialized_types, serialized_enums, using_statements):
        add(swift_identifier_name, cpp_identifier, 'identifier')
    for swift_identifier_name, cpp_identifier, _ in swift_ipc_identifiers(serialized_types, serialized_enums, using_statements):
        add(swift_identifier_name, cpp_identifier, 'ipc_identifier')
    for enum in serialized_enums:
        check_not_marked_both(enum.name, enum.namespace_and_name(), enum.is_swift(), enum.is_swift_ipc())
        if enum.is_swift():
            add(enum.name, enum.namespace_and_name(), 'option_set' if enum.is_option_set() else 'enum')
        elif enum.is_swift_ipc():
            add(enum.name, enum.namespace_and_name(), 'ipc_enum')
    for type in serialized_types:
        check_not_marked_both(type.name, type.namespace_and_name(), type.swift, type.swift_ipc)
        if type.swift:
            add(type.name, type.namespace_and_name(), 'ref_counted' if type.return_ref else 'struct')
        elif type.swift_ipc:
            add(type.name, type.namespace_and_name(), 'ipc_struct')
    for using_statement in using_statements:
        if using_statement.is_swift():
            add(using_statement.name.split('::')[-1], using_statement.name, 'variant')
    return names


def check_swift_type_references(cpp_type, context, swift_names, template=None, swift_ipc=False):
    """Checks that each type that cpp_type names, which swift_types maps to IPCTypes by its unqualified name,
    is the C++ type that has that Swift form, that the form is the one [SwiftIPC] generates if, and only if,
    swift_ipc, and that the type is held as C++ holds it."""
    cpp_type = swift_types.strip_cpp_type_decorations(cpp_type)
    match = re.fullmatch(r'([A-Za-z_][A-Za-z_0-9:]*)<(.+)>', cpp_type)
    if match:
        template = match.group(1).removeprefix('WTF::')
        arguments = swift_types.split_template_arguments(match.group(2))
        if template == 'Markable':
            arguments = arguments[:1]
        for argument in arguments:
            check_swift_type_references(argument, context, swift_names, template, swift_ipc)
        return

    cpp_name = cpp_type.removeprefix('::')
    if '::' not in cpp_name or cpp_name.startswith(('WTF::', 'std::')):
        return
    swift_name = cpp_name.rsplit('::', 1)[1]
    referenced = swift_names.get(swift_name)
    if referenced is not None and referenced.cpp_name != cpp_name:
        raise Exception(f'{context}: {cpp_name} would be {swift_qualified_name(swift_name)} in Swift, which is the Swift form of {referenced.cpp_name}.')
    if swift_ipc:
        if referenced is None or not referenced.is_swift_ipc():
            raise Exception(f'{context}: {cpp_name} has no Swift IPC form. It must be marked [SwiftIPC] in a .serialization.in file, or be an ObjectIdentifier whose tag type is marked [SwiftIPC] on its template: line; a type marked only [Swift] has a coder of another kind.')
        return
    if referenced is None:
        raise Exception(f'{context}: {cpp_name} has no Swift form. It must be marked [Swift] in a .serialization.in file, or be an ObjectIdentifier whose tag type is a template: of WTF::ObjectIdentifier or WTF::AtomicObjectIdentifier.')
    if referenced.is_swift_ipc():
        raise Exception(f'{context}: {cpp_name} has no Swift form, because it is marked [SwiftIPC], whose Swift form only Swift IPC messages can use.')
    if (template in ['Ref', 'RefPtr']) != (referenced.kind == 'ref_counted'):
        raise Exception(f'{context}: {cpp_name} must be held in a Ref or RefPtr if, and only if, it is marked [RefCounted].')
    if (template == 'OptionSet') != (referenced.kind == 'option_set'):
        raise Exception(f'{context}: {cpp_name} must be held in an OptionSet if, and only if, it is marked [OptionSet].')


def swift_type_and_coder(cpp_type, context, swift_names):
    try:
        swift_type, swift_coder = swift_types.swift_type_and_coder(cpp_type, cxx_name_coders=False)
    except swift_types.UnmappableSwiftType as error:
        raise Exception(f'{context}: {error}')
    check_swift_type_references(cpp_type, context, swift_names)
    return swift_type, swift_coder


def swift_ipc_type_and_coder(cpp_type, context, swift_names):
    try:
        swift_type, swift_coder = swift_types.swift_ipc_type_and_coder(cpp_type)
    except swift_types.UnmappableSwiftType as error:
        raise Exception(f'{context}: {error}')
    check_swift_type_references(cpp_type, context, swift_names, swift_ipc=True)
    return swift_type, swift_coder


# Attributes that [SwiftIPC] refuses now but is planned to support, so their errors say "yet".
_SWIFT_IPC_PLANNED_ATTRIBUTES = frozenset(['OptionSet', 'RefCounted'])


def swift_unsupported_suffix(attribute, name):
    return ' yet' if attribute == 'SwiftIPC' and name in _SWIFT_IPC_PLANNED_ATTRIBUTES else ''


def check_swift_type_attributes(type, context, attribute='Swift'):
    if 'CreateUsing' in type.attribute_names:
        raise Exception(f'{context}: types marked [{attribute}] do not support the attribute CreateUsing, because Swift would not make the checks that the C++ function may make.')
    compatible_attributes = _SWIFT_IPC_COMPATIBLE_TYPE_ATTRIBUTES if attribute == 'SwiftIPC' else _SWIFT_COMPATIBLE_TYPE_ATTRIBUTES
    for name in type.attribute_names:
        if name not in compatible_attributes:
            raise Exception(f'{context}: types marked [{attribute}] do not support the attribute {name}{swift_unsupported_suffix(attribute, name)}.')
    if type.cf_type is not None:
        raise Exception(f'{context}: wrapped CF types cannot be marked [{attribute}].')
    if type.is_webkit_secure_coding_type():
        raise Exception(f'{context}: webkit_secure_coding types cannot be marked [{attribute}].')
    if type.struct_or_class == 'alias' or type.alias is not None:
        raise Exception(f'{context}: aliases cannot be marked [{attribute}].')
    if type.members_are_subclasses:
        raise Exception(f'{context}: types serialized as their subclasses cannot be marked [{attribute}].')
    if type.templates or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', type.name):
        raise Exception(f'{context}: templates cannot be marked [{attribute}].')


def check_swift_ipc_namespace(namespace, context):
    if namespace is None:
        raise Exception(f'{context}: types marked [SwiftIPC] must be in a namespace, because Swift IPC names their coders by qualified C++ name.')


def check_swift_ipc_cxx_name(cpp_name, context):
    try:
        swift_types.swift_ipc_cxx_name(cpp_name)
    except swift_types.UnmappableSwiftType as error:
        raise Exception(f'{context}: {error}')


def swift_members(type, context, swift_names, attribute='Swift'):
    """The members of a struct or class in the order they are encoded, which starts with its parent class's."""
    if type.cf_type is not None or type.is_webkit_secure_coding_type() or type.members_are_subclasses:
        raise Exception(f'{context}: its parent class {type.namespace_and_name()} is not serialized as its members, so it has no Swift form.')
    members = []
    if type.parent_class_name is not None:
        if type.parent_class is None:
            raise Exception(f'{context}: its parent class {type.parent_class_name} is not described in a .serialization.in file, so it has no Swift form.')
        if attribute == 'SwiftIPC' and type.parent_class.create_using:
            raise Exception(f'{context}: its parent class {type.parent_class_name} has the attribute CreateUsing, and Swift would not make the checks that the C++ function may make.')
        members = swift_members(type.parent_class, context, swift_names, attribute)
    for member in type.members:
        member_context = f'{context}: member {member.name}'
        member_attributes = [member_attribute.split('=')[0] for member_attribute in member.attributes if member_attribute]
        if 'NotSerialized' in member_attributes:
            continue
        for member_attribute in member_attributes:
            if member_attribute not in _SWIFT_COMPATIBLE_MEMBER_ATTRIBUTES:
                raise Exception(f'{member_context}: types marked [{attribute}] do not support the member attribute {member_attribute}.')
        if member.condition is not None:
            raise Exception(f'{member_context}: types marked [{attribute}] cannot have conditional members, because Swift does not see every macro that C++ does, so could decode different members from the ones C++ encodes.')
        match = re.fullmatch(r'(?:m_(?=[A-Za-z_]))?([A-Za-z_][A-Za-z0-9_]*)(?:\(\))?', member.name)
        if not match:
            raise Exception(f'{member_context}: types marked [{attribute}] can only have members that are variables or member functions without arguments.')
        name = match.group(1)
        if name in _SWIFT_DISALLOWED_MEMBER_NAMES or name == 'self':
            raise Exception(f'{member_context}: it would be named {name} in Swift, which cannot be the name of a property.')
        if attribute == 'SwiftIPC':
            if name in _SWIFT_IPC_DECODING_FUNCTION_NAMES:
                raise Exception(f'{member_context}: it would be named {name} in Swift, which would hide {_SWIFT_IPC_DECODING_FUNCTION_NAMES[name]} in its decoding function.')
            swift_type, swift_coder = swift_ipc_type_and_coder(member.type, member_context, swift_names)
        else:
            swift_type, swift_coder = swift_type_and_coder(member.type, member_context, swift_names)
        members.append(SwiftMember(name, swift_type, swift_coder))
    return members


def check_swift_names_are_unique(names, context, what):
    seen = set()
    for name in names:
        if name in seen:
            raise Exception(f'{context}: more than one of its {what} would be named {name} in Swift.')
        seen.add(name)


def swift_conditional_lines(items, lines_for_item):
    result = []
    for item in items:
        lines = lines_for_item(item)
        if item.condition is None:
            result.extend(lines)
            continue
        indentation = lines[0][:len(lines[0]) - len(lines[0].lstrip())]
        result.append(f'{indentation}#if {item.condition}')
        result.extend(lines)
        result.append(f'{indentation}#endif')
    return result


def swift_coder_conformance(name, decode_lines, encode_lines, before_decode_lines=None):
    qualified_name = swift_qualified_name(name)
    result = []
    result.append(f'extension {qualified_name}: IPCCoder {{')
    if before_decode_lines:
        result.extend(before_decode_lines)
        result.append('')
    result.append(f'    static func decode(from decoder: inout IPC.SwiftDecoder) throws(IPCDecodingError) -> {qualified_name} {{')
    result.extend(decode_lines)
    result.append('    }')
    result.append('')
    result.append(f'    static func encode(_ value: {qualified_name}, to encoder: IPC.SwiftReplyEncoder) {{')
    result.extend(encode_lines)
    result.append('    }')
    result.append('}')
    return result


def swift_guarded(condition, lines):
    if condition is None:
        return lines
    return [f'#if {condition}'] + lines + ['#endif']


def generate_swift_struct(type, swift_names):
    context = f'[Swift] {type.namespace_and_name()}'
    check_swift_type_attributes(type, context)
    members = swift_members(type, context, swift_names)
    check_swift_names_are_unique([member.name for member in members], context, 'members')
    name = type.name
    qualified_name = swift_qualified_name(name)

    result = []
    result.append(f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{')
    result.append(f'    struct {name}: Sendable, Equatable {{')
    result.extend(f'        var {swift_identifier(member.name)}: {member.type}' for member in members)
    result.append('    }')
    result.append('}')
    result.append('')
    decoding_initializer = ['    fileprivate init(ipcDecodingFrom decoder: inout IPC.SwiftDecoder) throws(IPCDecodingError) {']
    decoding_initializer.extend(f'        self.{swift_identifier(member.name)} = try {member.coder}.decode(from: &decoder)' for member in members)
    decoding_initializer.append('    }')
    result.extend(swift_coder_conformance(
        name,
        [f'        try {qualified_name}(ipcDecodingFrom: &decoder)'],
        [f'        {member.coder}.encode(value.{swift_identifier(member.name)}, to: encoder)' for member in members],
        decoding_initializer))
    return swift_guarded(swift_condition(type.condition, context), result)


def check_swift_enum_attributes(enum, context, attribute='Swift'):
    compatible_attributes = _SWIFT_IPC_COMPATIBLE_ENUM_ATTRIBUTES if attribute == 'SwiftIPC' else _SWIFT_COMPATIBLE_ENUM_ATTRIBUTES
    for name in enum.attribute_list():
        if name.split('=')[0] not in compatible_attributes:
            raise Exception(f'{context}: enums marked [{attribute}] do not support the attribute {name}{swift_unsupported_suffix(attribute, name.split("=")[0])}.')


def check_swift_enum_values(enum, context, attribute='Swift'):
    if not enum.valid_values:
        raise Exception(f'{context}: an enum marked [{attribute}] must list its values.')
    for value in enum.valid_values:
        if value.condition is not None:
            raise Exception(f'{context}: value {value.name}: enums marked [{attribute}] cannot have conditional values, because Swift does not see every macro that C++ does, so could accept different values from the ones C++ encodes.')


def swift_enum_case_names(enum, context):
    case_names = [swift_lower_camel_case(value.name) for value in enum.valid_values]
    check_swift_names_are_unique(case_names, context, 'values')
    if 'rawValue' in case_names:
        raise Exception(f'{context}: a value would be named rawValue in Swift.')
    return case_names


def generate_swift_enum(enum):
    context = f'[Swift] {enum.namespace_and_name()}'
    check_swift_enum_attributes(enum, context)
    values = enum.valid_values
    check_swift_enum_values(enum, context)

    if enum.underlying_type == 'bool':
        if len(values) != 2:
            raise Exception(f'{context}: a bool enum marked [Swift] must have exactly two values.')
        raw_type, raw_coder = 'UInt8', 'Bool'
    else:
        try:
            raw_type, raw_coder = swift_types.swift_type_and_coder(enum.underlying_type)
        except swift_types.UnmappableSwiftType as error:
            raise Exception(f'{context}: {error}')
        if not re.fullmatch(r'U?Int(8|16|32|64)', raw_type):
            raise Exception(f'{context}: the underlying type of an enum marked [Swift] must be an integer type or bool.')
        if enum.is_option_set() and not raw_type.startswith('U'):
            raise Exception(f'{context}: the underlying type of an OptionSet marked [Swift] must be unsigned.')
        if enum.is_option_set() and len(values) > int(re.search(r'\d+', raw_type).group(0)):
            raise Exception(f'{context}: it has more values than {enum.underlying_type} has bits.')

    case_names = swift_enum_case_names(enum, context)
    cases = [SwiftMember(swift_identifier(case_name), None, None, index) for index, case_name in enumerate(case_names)]

    name = enum.name
    qualified_name = swift_qualified_name(name)
    result = []
    result.append(f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{')
    if enum.is_option_set():
        result.append(f'    struct {name}: OptionSet, Sendable, Hashable {{')
        result.append(f'        let rawValue: {raw_type}')
        result.append('')
        result.extend(f'        static let {case.name} = {name}(rawValue: 1 << {case.index})' for case in cases)
        result.append('    }')
        decode_lines = [f'        let value = {qualified_name}(rawValue: try {raw_coder}.decode(from: &decoder))']
        decode_lines.append('        var unknownValues = value')
        decode_lines.extend(f'        unknownValues.subtract(.{case.name})' for case in cases)
        decode_lines.append('        guard unknownValues.isEmpty else {')
        decode_lines.append('            throw IPCDecodingError()')
        decode_lines.append('        }')
        decode_lines.append('        return value')
        encode_lines = [f'        {raw_coder}.encode(value.rawValue, to: encoder)']
    else:
        result.append(f'    enum {name}: {raw_type}, Sendable, Hashable {{')
        result.extend(f'        case {case.name} = {case.index}' for case in cases)
        result.append('    }')
        if enum.underlying_type == 'bool':
            raw_value = f'try {raw_coder}.decode(from: &decoder) ? 1 : 0'
            encode_lines = [f'        {raw_coder}.encode(value.rawValue != 0, to: encoder)']
        else:
            raw_value = f'try {raw_coder}.decode(from: &decoder)'
            encode_lines = [f'        {raw_coder}.encode(value.rawValue, to: encoder)']
        decode_lines = [f'        guard let value = {qualified_name}(rawValue: {raw_value}) else {{']
        decode_lines.append('            throw IPCDecodingError()')
        decode_lines.append('        }')
        decode_lines.append('        return value')
    result.append('}')
    result.append('')
    result.extend(swift_coder_conformance(name, decode_lines, encode_lines))
    return swift_guarded(swift_condition(enum.condition, context), result)


def swift_variant_case_name(cpp_type):
    words = []
    for qualified_name in re.findall(r'[A-Za-z_][A-Za-z_0-9]*(?:::[A-Za-z_][A-Za-z_0-9]*)*', cpp_type):
        if qualified_name in ['const', 'struct', 'class', 'enum'] or qualified_name.removeprefix('WTF::') == 'Ref':
            continue
        try:
            swift_type, swift_coder = swift_types.swift_type_and_coder(qualified_name)
        except swift_types.UnmappableSwiftType:
            swift_type, swift_coder = None, None
        if swift_type is not None and swift_type == swift_coder and '.' not in swift_type:
            # A primitive, like uint8_t, is named after its Swift type.
            words.append(swift_type.lower() if not words else swift_type)
            continue
        word = qualified_name.rsplit('::', 1)[-1]
        words.append(swift_lower_camel_case(word) if not words else word[0].upper() + word[1:])
    return ''.join(words)


def generate_swift_variant(using_statement, swift_names):
    context = f'[Swift] {using_statement.name}'
    for attribute in attribute_list(using_statement.attributes):
        if attribute != 'Swift':
            raise Exception(f'{context}: using statements marked [Swift] do not support the attribute {attribute}.')
    if any(line.strip().startswith('#') for line in using_statement.alias_lines):
        raise Exception(f'{context}: a Variant marked [Swift] cannot have conditional alternatives.')
    match = re.fullmatch(r'(?:WTF::)?Variant<(.*)>', ' '.join(line.strip() for line in using_statement.alias_lines))
    if not match:
        raise Exception(f'{context}: only using statements of a Variant can be marked [Swift].')
    alternatives = swift_types.split_template_arguments(match.group(1).strip())
    if len(alternatives) > 255:
        raise Exception(f'{context}: it has more alternatives than IPC can encode.')

    cases = []
    for alternative in alternatives:
        if alternative == 'std::monostate':
            cases.append(SwiftMember('empty', None, None))
            continue
        swift_type, swift_coder = swift_type_and_coder(alternative, f'{context}: alternative {alternative}', swift_names)
        cases.append(SwiftMember(swift_variant_case_name(alternative), swift_type, swift_coder))
    check_swift_names_are_unique([case.name for case in cases], context, 'alternatives')

    name = using_statement.name.split('::')[-1]
    result = []
    result.append(f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{')
    result.append(f'    enum {name}: Sendable, Equatable {{')
    for case in cases:
        result.append(f'        case {swift_identifier(case.name)}' + (f'({case.type})' if case.type else ''))
    result.append('    }')
    result.append('}')
    result.append('')
    decode_lines = ['        switch try UInt8.decode(from: &decoder) {']
    encode_lines = ['        switch value {']
    for index, case in enumerate(cases):
        decode_lines.append(f'        case {index}:')
        if case.type:
            decode_lines.append(f'            return .{swift_identifier(case.name)}(try {case.coder}.decode(from: &decoder))')
            encode_lines.append(f'        case .{swift_identifier(case.name)}(let alternative):')
            encode_lines.append(f'            UInt8.encode({index}, to: encoder)')
            encode_lines.append(f'            {case.coder}.encode(alternative, to: encoder)')
        else:
            decode_lines.append(f'            return .{swift_identifier(case.name)}')
            encode_lines.append(f'        case .{swift_identifier(case.name)}:')
            encode_lines.append(f'            UInt8.encode({index}, to: encoder)')
    decode_lines.append('        default:')
    decode_lines.append('            throw IPCDecodingError()')
    decode_lines.append('        }')
    encode_lines.append('        }')
    result.extend(swift_coder_conformance(name, decode_lines, encode_lines))
    return swift_guarded(swift_condition(using_statement.condition, context), result)


def generate_swift_identifiers(identifiers):
    result = []
    emitted = set()
    for swift_identifier_name, _ in identifiers:
        if swift_identifier_name in emitted:
            continue
        emitted.add(swift_identifier_name)
        result.append(f'    struct {swift_identifier_name}: IPCObjectIdentifier {{')
        result.append('        let value: IPCObjectIdentifierValue')
        result.append('    }')
    if not result:
        return []
    return [f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{'] + result + ['}']


def check_swift_cxx_name(cpp_names, cpp_name, namespace):
    """The name in namespace of a C++ type's Swift form, after checking that no other C++ type in cpp_names, by
    name in namespace, has it."""
    name = swift_types.swift_cxx_name(cpp_name)
    if cpp_names.setdefault(name, cpp_name) != cpp_name:
        raise Exception(f'{cpp_names[name]} and {cpp_name} would both be {namespace}.{name} in Swift.')
    return name


def generate_swift_cxx_names(identifiers, serialized_types, serialized_enums, using_statements):
    """IPCTypes.CxxName, which names the Swift form of each C++ type by the C++ type's qualified name. The message
    generator spells coders this way, so a message naming a C++ type without a Swift form does not compile."""
    types = [(cpp_identifier, swift_identifier_name, None) for swift_identifier_name, cpp_identifier in identifiers]
    types += [(enum.namespace_and_name(), enum.name, enum.condition) for enum in serialized_enums if enum.is_swift()]
    types += [(type.namespace_and_name(), type.name, type.condition) for type in serialized_types if type.swift]
    types += [(using_statement.name, using_statement.name.split('::')[-1], using_statement.condition) for using_statement in using_statements if using_statement.is_swift()]
    if not types:
        return []

    cpp_names = {}
    aliases = []
    for cpp_name, swift_name, condition in types:
        cpp_name = cpp_name.removeprefix('::')
        swift_type_condition = swift_condition(condition, f'[Swift] {cpp_name}')
        alias = SwiftCxxName(check_swift_cxx_name(cpp_names, cpp_name, swift_qualified_name(swift_types.SWIFT_CXX_NAMES)), swift_name, swift_type_condition)
        if not any(existing.name == alias.name and existing.condition == alias.condition for existing in aliases):
            aliases.append(alias)

    result = [f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{']
    result.append('    /// The Swift forms of C++ types by qualified C++ name, so Swift naming a C++ type that has none does not compile.')
    result.append(f'    enum {swift_types.SWIFT_CXX_NAMES} {{')
    result.extend(swift_conditional_lines(sorted(aliases, key=lambda alias: alias.name),
                                          lambda alias: [f'        typealias {alias.name} = {swift_qualified_name(alias.swift_name)}']))
    result.append('    }')
    result.append('}')
    return result


def swift_line_comments(block_comment):
    result = []
    for line in block_comment.strip().split('\n'):
        line = line.strip().removeprefix('/*').removesuffix('*/').strip().removeprefix('*').strip()
        result.append(f'// {line}' if line else '//')
    return result


def generate_swift(serialized_types, serialized_enums, using_statements):
    swift_names = swift_type_names(serialized_types, serialized_enums, using_statements)
    identifiers = swift_identifiers(serialized_types, serialized_enums, using_statements)
    declarations = [generate_swift_identifiers(identifiers)]
    for enum in serialized_enums:
        if enum.is_swift():
            declarations.append(generate_swift_enum(enum))
    for type in serialized_types:
        if type.swift:
            declarations.append(generate_swift_struct(type, swift_names))
    for using_statement in using_statements:
        if using_statement.is_swift():
            declarations.append(generate_swift_variant(using_statement, swift_names))
    declarations.append(generate_swift_cxx_names(identifiers, serialized_types, serialized_enums, using_statements))

    result = swift_line_comments(_license_header)
    result.append('')
    result.append(f'#if {SWIFT_FILE_CONDITION}')
    result.append('')
    result.append('import WebKit_Internal')
    for declaration in declarations:
        if declaration:
            result.append('')
            result.extend(declaration)
    result.append('')
    result.append('#endif')
    result.append('')
    return '\n'.join(result)


def swift_ipc_coder(cpp_name, swift_type, decode_lines, encode_lines):
    """The coder of a Swift IPC form, in IPCWire.CxxName under the qualified C++ name, so the names of generated
    coders can neither collide with the runtime's own coders nor with each other."""
    result = [f'extension {SWIFT_IPC_CXX_NAMES} {{']
    result.append(f'    enum {swift_types.swift_cxx_name(cpp_name)}: IPCArgumentCoder {{')
    result.append(f'        static func decode(from decoder: inout IPCDecoder) throws(IPCDecodingFailure) -> {swift_type} {{')
    result.extend(decode_lines)
    result.append('        }')
    result.append('')
    result.append(f'        static func encode(_ value: borrowing {swift_type}, to encoder: inout IPCEncoder) {{')
    result.extend(encode_lines)
    result.append('        }')
    result.append('    }')
    result.append('}')
    return result


def generate_swift_ipc_identifier(name, cpp_name, condition):
    result = [f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{']
    result.append(f'    struct {name}: IPCIdentifier {{')
    result.append('        let rawValue: UInt64')
    result.append('')
    result.append('        init?(rawValue: UInt64) {')
    result.append('            guard rawValue != 0, rawValue != .max else {')
    result.append('                return nil')
    result.append('            }')
    result.append('            self.rawValue = rawValue')
    result.append('        }')
    result.append('    }')
    result.append('}')
    result.append('')
    result.append(f'extension {SWIFT_IPC_CXX_NAMES} {{')
    result.append(f'    typealias {swift_types.swift_cxx_name(cpp_name)} = {swift_types.SWIFT_IPC_CODERS_NAMESPACE}.Identifier<{swift_qualified_name(name)}>')
    result.append('}')
    return swift_guarded(swift_condition(condition, f'[SwiftIPC] {cpp_name}'), result)


def generate_swift_ipc_enum(enum):
    context = f'[SwiftIPC] {enum.namespace_and_name()}'
    if enum.underlying_type == 'bool':
        raise Exception(f'{context}: bool enums cannot be marked [SwiftIPC] yet.')
    check_swift_enum_attributes(enum, context, 'SwiftIPC')
    check_swift_ipc_namespace(enum.namespace, context)
    check_swift_enum_values(enum, context, 'SwiftIPC')
    try:
        raw_type, raw_coder = swift_types.swift_ipc_type_and_coder(enum.underlying_type)
    except swift_types.UnmappableSwiftType as error:
        raise Exception(f'{context}: {error}')
    if not re.fullmatch(r'U?Int(8|16|32|64)', raw_type):
        raise Exception(f'{context}: the underlying type of an enum marked [SwiftIPC] must be an integer type.')
    case_names = swift_enum_case_names(enum, context)

    qualified_name = swift_qualified_name(enum.name)
    result = [f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{']
    result.append(f'    enum {enum.name}: {raw_type}, Sendable {{')
    result.extend(f'        case {swift_types.swift_ipc_name(case_name)} = {index}' for index, case_name in enumerate(case_names))
    result.append('    }')
    result.append('}')
    result.append('')
    # The generated C++ asserts this numbering, so this rejects exactly the values that C++'s isValidEnum rejects.
    decode_lines = [f'            guard let value = {qualified_name}(rawValue: try {raw_coder}.decode(from: &decoder)) else {{']
    decode_lines.append('                throw IPCDecodingFailure()')
    decode_lines.append('            }')
    decode_lines.append('            return value')
    encode_lines = [f'            {raw_coder}.encode(value.rawValue, to: &encoder)']
    result.extend(swift_ipc_coder(enum.namespace_and_name(), qualified_name, decode_lines, encode_lines))
    return swift_guarded(swift_condition(enum.condition, context), result)


def generate_swift_ipc_struct(type, swift_names):
    context = f'[SwiftIPC] {type.namespace_and_name()}'
    check_swift_type_attributes(type, context, 'SwiftIPC')
    check_swift_ipc_namespace(type.namespace, context)
    members = swift_members(type, context, swift_names, 'SwiftIPC')
    if not members:
        raise Exception(f'{context}: types marked [SwiftIPC] must serialize at least one member, because a vector checks its element count against the bytes left, so each element must take at least one byte.')
    check_swift_names_are_unique([member.name for member in members], context, 'members')

    qualified_name = swift_qualified_name(type.name)
    result = [f'extension {swift_types.SWIFT_TYPES_NAMESPACE} {{']
    result.append(f'    struct {type.name}: Sendable, Equatable {{')
    result.extend(f'        var {swift_types.swift_ipc_name(member.name)}: {member.type}' for member in members)
    result.append('    }')
    result.append('}')
    result.append('')
    decode_lines = [f'            let {swift_types.swift_ipc_name(member.name)} = try {member.coder}.decode(from: &decoder)' for member in members]
    arguments = [f'{swift_types.swift_ipc_name(member.name, as_label=True)}: {swift_types.swift_ipc_name(member.name)}' for member in members]
    decode_lines.extend(swift_types.swift_wrapped_list(' ' * 12, f'return {qualified_name}', arguments))
    encode_lines = [f'            {member.coder}.encode(value.{swift_types.swift_ipc_name(member.name)}, to: &encoder)' for member in members]
    result.extend(swift_ipc_coder(type.namespace_and_name(), qualified_name, decode_lines, encode_lines))
    return swift_guarded(swift_condition(type.condition, context), result)


def generate_swift_ipc_types(serialized_types, serialized_enums, using_statements):
    """GeneratedIPCTypes.swift: the Swift forms of the types marked [SwiftIPC], for Swift IPC messages."""
    swift_names = swift_type_names(serialized_types, serialized_enums, using_statements)
    for using_statement in using_statements:
        if using_statement.is_swift_ipc():
            raise Exception(f'[SwiftIPC] {using_statement.name}: using statements cannot be marked [SwiftIPC] yet.')
    identifiers = swift_ipc_identifiers(serialized_types, serialized_enums, using_statements)
    enums = [enum for enum in serialized_enums if enum.is_swift_ipc()]
    types = [type for type in serialized_types if type.swift_ipc]

    for item in enums + types:
        check_swift_ipc_cxx_name(item.namespace_and_name(), f'[SwiftIPC] {item.namespace_and_name()}')

    declarations = [generate_swift_ipc_identifier(*identifier) for identifier in identifiers]
    declarations += [generate_swift_ipc_enum(enum) for enum in enums]
    declarations += [generate_swift_ipc_struct(type, swift_names) for type in types]

    result = swift_line_comments(_license_header)
    result.append('')
    result.extend(f'#if {condition}' for condition in swift_types.SWIFT_IPC_FILE_CONDITIONS)
    # Inside the conditions, so that a file whose code is compiled out needs no module.
    imports = swift_types.swift_ipc_import_lines([line for declaration in declarations for line in declaration])
    if imports:
        result.append('')
        result.extend(imports)
    for declaration in declarations:
        result.append('')
        result.extend(declaration)
    result.append('')
    result.extend(['#endif'] * len(swift_types.SWIFT_IPC_FILE_CONDITIONS))
    result.append('')
    return '\n'.join(result)


def swift_enum_value_assertions(enum):
    if enum.is_swift():
        swift_file = 'GeneratedSerializers.swift'
    elif enum.is_swift_ipc():
        swift_file = 'GeneratedIPCTypes.swift'
    else:
        return []
    result = []
    result.append(f'static_assert(sizeof(std::underlying_type_t<{enum.namespace_and_name()}>) == sizeof({enum.underlying_type}), "{swift_qualified_name(enum.name)} in {swift_file} has the size of the underlying type in .serialization.in");')
    for index, valid_value in enumerate(enum.valid_values):
        value = f'static_cast<{enum.underlying_type}>({enum.namespace_and_name()}::{valid_value.name})'
        if enum.is_option_set():
            assertion = f'{value} == (1ull << {index})'
        else:
            assertion = f'!{value}' if not index else f'{value} == {index}'
        result.append(f'static_assert({assertion}, "{swift_qualified_name(enum.name)} in {swift_file} numbers values in .serialization.in order");')
    return result


def swift_ipc_identifier_assertions(type):
    """That the C++ type of each identifier marked [SwiftIPC] is the identifier of its template: line, as Swift encodes it."""
    if not is_object_identifier(type):
        return []
    result = []
    for template in type.templates:
        if not template.swift_ipc:
            continue
        identifier, cpp_identifier = object_identifier_name(template)
        result.append(f'static_assert(std::is_same_v<{cpp_identifier}, {type.namespace_and_name()}<{template.specialization()}>>, "{swift_qualified_name(identifier)} in GeneratedIPCTypes.swift encodes {cpp_identifier} as the {type.namespace_and_name()} of its template: line in .serialization.in");')
    return result


def main(argv):
    parser = argparse.ArgumentParser(description='Generate serializers from input files', fromfile_prefix_chars='@')
    parser.add_argument('file_extension', help='File extension for output files')
    parser.add_argument('input_files', nargs='+', help='Input files to process')
    parser.add_argument('--output-dir', help='Directory for output files')
    parser.add_argument('--opaque-ipc-types-tracking-file', action='append', default=[],
                        help='Additional opaque_ipc_types tracking file, for example one supplied by WebKitAdditions.')
    parser.add_argument('--split-by-directory', action='store_true',
                        help='Emit per-domain GeneratedSerializers<Domain>.{ext} files instead of a single GeneratedSerializers.{ext}.')
    parser.add_argument('--write-if-changed', action='store_true',
                        help='Do not rewrite output files whose contents did not change, so that build systems that check whether outputs changed (like ninja\'s restat) do not rebuild their dependents.')

    args = parser.parse_args(argv[1:])

    for tracking_file_path in args.opaque_ipc_types_tracking_file:
        opaque_ipc_types.load_tracking_file(tracking_file_path)
        OPAQUE_TYPES.update(opaque_ipc_types.alias_params.keys())

    serialized_types = []
    serialized_enums = []
    using_statements = []
    objc_wrapped_types = []
    headers = []
    header_set = set()
    header_set.add(ConditionalHeader('"FormDataReference.h"', None))
    bundle_header_sets = {}
    additional_forward_declarations_list = []
    file_extension = args.file_extension
    output_dir = args.output_dir
    split_by_directory = args.split_by_directory

    input_files = args.input_files

    for input_file in input_files:
        bundle = derive_bundle(input_file)
        with open(input_file) as file:
            new_types, new_enums, new_headers, new_using_statements, new_additional_forward_declarations, new_objc_wrapped_types = parse_serialized_types(file)
            for type in new_types:
                type.enforce_opaque_ipc_types_usage()
                type.bundle = bundle
                serialized_types.append(type)
            for enum in new_enums:
                enum.bundle = bundle
                serialized_enums.append(enum)
            for using_statement in new_using_statements:
                using_statement.enforce_opaque_ipc_types_usage()
                using_statements.append(using_statement)
            for header in new_headers:
                header_set.add(header)
                bundle_header_sets.setdefault(bundle, set()).add(header)
            for declaration in new_additional_forward_declarations:
                additional_forward_declarations_list.append(declaration)
            for objc_wrapped_type in new_objc_wrapped_types:
                objc_wrapped_types.append(objc_wrapped_type)
    headers = sorted(header_set)

    serialized_types = resolve_inheritance(serialized_types)
    swift_source = generate_swift(serialized_types, serialized_enums, using_statements)
    swift_ipc_source = generate_swift_ipc_types(serialized_types, serialized_enums, using_statements)

    if output_dir and not os.path.exists(output_dir):
        os.makedirs(output_dir)

    def output_path(filename):
        if output_dir:
            return os.path.join(output_dir, filename)
        return filename

    write_output(output_path('GeneratedSerializers.h'), generate_header(serialized_types, serialized_enums, additional_forward_declarations_list), args.write_if_changed)
    if split_by_directory:
        # Emit one .{ext} per bundle. Each bundle file is always emitted
        # (even if empty) so CMake/Xcode output lists stay deterministic. The
        # Common bundle catches inputs that don't match any prefix
        # (e.g. WebCore-generated inputs that aren't under Source/WebKit/).
        for bundle in ALL_BUNDLES:
            # Only include this bundle's own headers, so other bundles' headers don't slow it down or rebuild it.
            bundle_headers = sorted(bundle_header_sets.get(bundle, set()))
            write_output(output_path(f'GeneratedSerializers{bundle}.{file_extension}'), generate_impl(serialized_types, serialized_enums, bundle_headers, False, [], bundle_filter=bundle), args.write_if_changed)
    else:
        write_output(output_path('GeneratedSerializers.%s' % file_extension), generate_impl(serialized_types, serialized_enums, headers, False, []), args.write_if_changed)
    write_output(output_path('WebKitPlatformGeneratedSerializers.%s' % file_extension), generate_impl(serialized_types, serialized_enums, headers, True, objc_wrapped_types), args.write_if_changed)
    write_output(output_path('SerializedTypeInfo.%s' % file_extension), generate_serialized_type_info(serialized_types, serialized_enums, headers, using_statements, objc_wrapped_types), args.write_if_changed)
    write_output(output_path('GeneratedWebKitSecureCoding.h'), generate_webkit_secure_coding_header(serialized_types), args.write_if_changed)
    write_output(output_path('GeneratedWebKitSecureCoding.%s' % file_extension), generate_webkit_secure_coding_impl(serialized_types, headers), args.write_if_changed)
    write_output(output_path('GeneratedSerializers.swift'), swift_source, args.write_if_changed)
    write_output(output_path('GeneratedIPCTypes.swift'), swift_ipc_source, args.write_if_changed)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
