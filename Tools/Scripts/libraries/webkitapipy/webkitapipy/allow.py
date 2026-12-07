# Copyright (C) 2025 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1. Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2. Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
# PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
# CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
# EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
# PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
# PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
# OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

from __future__ import annotations

import base64
import binascii
import hashlib
import json
import re
import sys
from dataclasses import dataclass, field
from decimal import Decimal
from pathlib import Path
from enum import Enum
from typing import Any, Iterator, Mapping, NamedTuple, Optional, Union

if sys.version_info < (3, 11):
    from webkitapipy._vendor import tomli as tomllib
else:
    import tomllib

if sys.version_info < (3, 11):
    class StrEnum(str, Enum):
        def __str__(self):
            return self.value
else:
    from enum import StrEnum

VERSION_REQ = re.compile(r'(?P<platform>[a-zA-Z]+) ?(?P<op>==|!=|>|>=|<=|<) '
                         r'?(?P<version>\d+(\.\d+\*?|\.\*)?)', flags=re.ASCII)

@dataclass
class AllowedSPI:
    reason: AllowedReason
    bugs: Bugs

    symbols: list[str]
    selectors: list[Selector]
    classes: list[str]
    swift_decls: list[SwiftDecl] = field(default_factory=list)

    requires: list[str] = field(default_factory=list)
    requires_os: list[RequiredVersion] = field(default_factory=list)
    requires_sdk: list[RequiredVersion] = field(default_factory=list)
    allow_unused: bool = False

    class Selector(NamedTuple):
        name: str
        class_: Optional[str]

    class Bugs(NamedTuple):
        request: Optional[str]
        cleanup: Optional[str]

    class RequiredVersion(NamedTuple):
        platform: str
        operator: str
        version: str

    @dataclass(frozen=True)
    class SwiftDecl:
        name: str
        type_kinds: Optional[Mapping[str, str]] = None
        extension: Optional[str] = None
        extension_base_depth: Optional[int] = None

class AllowedReason(StrEnum):
    LEGACY = 'legacy'

    # For SPI that we intend to replace with API before the next release.
    TEMPORARY_USAGE = 'temporary-usage'

    # For pre-adopting new API before it is available in the SDK. There should
    # be no active `staging` entries when WebKit ships.
    STAGING = 'staging'

    # For SPI implementing non-essential web engine features that a browser
    # vendor would either not use or provide their own implementation.
    NOT_WEB_ESSENTIAL = 'not-web-essential'

    # For SPI that has same behavior as API except in internal builds.
    EQUIVALENT_API = 'equivalent-api'


def _transform_wildcard_version(op: str, version: str) -> tuple[str, str]:
    '''
    As syntactic sugar, transform a gte (<=) version clause ending in a
    wildcard into its logical equivalent. This is helpful to avoid writing what
    appear to be unreleased marketing versions in allowlists. For example:

        iOS <= 26.*      =>     iOS < 27.00
        iOS <= 26.3*     =>     iOS < 26.40
    '''
    if op != '<=':
        raise ValueError(op)

    new_version = Decimal(version.replace('*', '99'))
    # `exponent` represents the location of the decimal point, which varies
    # based on where the "*" appeared. For example: 26.* => 26.99 => E -2
    _, _, exponent = new_version.as_tuple()
    assert isinstance(exponent, int), \
        f'exponent of version number "{version}" outside representible bounds'
    # Increment to the next possible new_version number.
    new_version += Decimal(10) ** exponent
    # Major and minor components must be no more than two digits.
    new_version = min(new_version, Decimal('99.99'))
    return '<', f'{new_version:.2f}'


def _encode_declaration(item: list[Any]) -> bytes:
    return json.dumps(item, sort_keys=True, separators=(',', ':')).encode()


def _canonical_declarations(spi: AllowedSPI
                            ) -> Iterator[tuple[str, tuple[bytes, ...]]]:
    '''
    For each declaration in an allowlist entry, yield a human-readable label
    and the canonical byte encodings that a guard may contain for it. The
    first encoding is the declaration's own; any others are less specific
    declarations that cover it. Conditions (`requires`, `requires-os`,
    `requires-sdk`) are deliberately not part of the encoding.
    '''
    for sym in spi.symbols:
        # Symbols are stored with their implicit leading underscore.
        yield f'symbol "{sym[1:]}"', (_encode_declaration(['symbol', sym]),)
    for cls in spi.classes:
        yield f'class "{cls}"', (_encode_declaration(['class', cls]),)
    for sel in spi.selectors:
        encodings: tuple[bytes, ...] = (
            _encode_declaration(['selector', sel.name, sel.class_]),)
        if sel.class_ is not None:
            # Narrowing a guarded selector from any class ("?") to a specific
            # one is allowed, since it is sometimes needed to resolve
            # ambiguities. Widening or changing the class is not.
            encodings += (_encode_declaration(['selector', sel.name, None]),)
        yield (f'selector "{sel.name}" (class "{sel.class_ or "?"}")',
               encodings)
    for decl in spi.swift_decls:
        label = f'swift-decl "{decl.name}"'
        if decl.extension:
            label += f' (extension "{decl.extension}")'
        yield label, (_encode_declaration([
            'swift-decl', decl.name,
            dict(decl.type_kinds) if decl.type_kinds else None,
            decl.extension, decl.extension_base_depth]),)


class _NoNewAdditionsGuard:
    '''
    A bloom filter over the declarations in an allowlist, stored in its
    optional top-level `no-new-additions-guard` key. When present, every
    declaration in the allowlist must be in the filter, so entries can be
    removed but not added. This protects allowlists like the legacy ones, which
    should only ever shrink.

    This module intentionally provides no way to build a filter. New SPI usage
    belongs in an allowlist without a guard, in a non-legacy entry with a
    request bug. Changes to a guard are made out of band by the SPI audit
    owners. See https://github.com/WebKit/WebKit/wiki/Using-SPI-on-Apple-platforms.

    Format: base64 (whitespace ignored) of `[version][k][bit array]`. For
    each of `k` hash functions `i`, a declaration's bit index is the first 8
    bytes (big-endian) of SHA-256(DOMAIN + bytes([i]) + canonical declaration),
    modulo the number of bits. Bit `n` is `1 << (n % 8)` of byte `n // 8`.
    A guard is built from each declaration's own (first) canonical encoding.
    '''
    VERSION = 1
    DOMAIN = b'webkitapipy-no-new-additions\0'

    def __init__(self, k: int, bits: bytes):
        self.k = k
        self.bits = bits

    @classmethod
    def from_string(cls, value: str) -> _NoNewAdditionsGuard:
        try:
            raw = base64.b64decode(''.join(value.split()), validate=True)
        except binascii.Error as error:
            raise ValueError('no-new-additions-guard is not valid base64: '
                             f'{error}') from error
        if len(raw) < 3:
            raise ValueError('no-new-additions-guard is too short')
        version, k, bits = raw[0], raw[1], raw[2:]
        if version != cls.VERSION:
            raise ValueError('no-new-additions-guard has unsupported version '
                             f'{version}')
        if k == 0:
            raise ValueError('no-new-additions-guard has no hash functions')
        return cls(k, bits)

    def __contains__(self, canonical: bytes) -> bool:
        m = len(self.bits) * 8
        for i in range(self.k):
            digest = hashlib.sha256(self.DOMAIN + bytes([i]) + canonical).digest()
            n = int.from_bytes(digest[:8], 'big') % m
            if not self.bits[n // 8] & (1 << (n % 8)):
                return False
        return True


@dataclass
class AllowList:
    allowed_spi: list[AllowedSPI]

    @classmethod
    def from_dict(cls, doc: dict[str, Any]) -> AllowList:
        entries = []
        seen_syms: dict[Union[str, AllowedSPI.Selector], AllowedSPI] = {}
        seen_sels: dict[Union[str, AllowedSPI.Selector], AllowedSPI] = {}
        seen_clss: dict[Union[str, AllowedSPI.Selector], AllowedSPI] = {}
        for reason in AllowedReason:
            for entry in doc.pop(reason.value, []):
                clss = entry.pop('classes', [])
                reqs = entry.pop('requires', [])
                sels = []
                for sel in entry.pop('selectors', []):
                    receiver = sel.get('class')
                    sels.append(AllowedSPI.Selector(sel['name'],
                                                    None if receiver == '?' else receiver))
                # Symbols use C-style name mangling rules (implicit leading
                # underscore), so that the names of C symbols in allowlists
                # match their spelling in code. Internally, symbols are tracked
                # in their raw form.
                syms = []
                for sym in entry.pop('symbols', []):
                    syms.append(f'_{sym}')

                swift_decls = []
                for decl in entry.pop('swift-decls', []):
                    decl = AllowedSPI.SwiftDecl(**decl)
                    swift_decls.append(decl)

                bugs = AllowedSPI.Bugs(entry.pop('request', None),
                                       entry.pop('cleanup', None))
                allow_unused = bool(entry.pop('allow-unused', False))

                requires_os: list[AllowedSPI.RequiredVersion] = []
                requires_sdk: list[AllowedSPI.RequiredVersion] = []
                for required_versions, key in ((requires_os, 'requires-os'),
                                               (requires_sdk, 'requires-sdk')):
                    for clause in entry.pop(key, []):
                        m = VERSION_REQ.fullmatch(clause)
                        if not m:
                            raise ValueError('unmatched requirement '
                                             f'clause: "{clause}"')
                        platform, op, version = m.group('platform', 'op',
                                                        'version')
                        if version.endswith('*'):
                            if op != '<=':
                                raise ValueError('wildcard in required version '
                                                 'only supported when operator '
                                                 f'is "<=": "{clause}"')
                            op, version = _transform_wildcard_version(op, version)
                        required_versions.append(
                            AllowedSPI.RequiredVersion(platform, op,
                                                       version))
                allow = AllowedSPI(reason=reason, bugs=bugs, symbols=syms,
                                   selectors=sels, classes=clss,
                                   swift_decls=swift_decls, requires=reqs,
                                   allow_unused=allow_unused,
                                   requires_os=requires_os,
                                   requires_sdk=requires_sdk)

                if reason == AllowedReason.TEMPORARY_USAGE:
                    if not bugs.cleanup:
                        # Typically a temporary-use entry should have *both* a
                        # request and cleanup bug, but in some cases the
                        # temporary usage does not require new API to resolve.
                        # For example, using SPI to work around a bug in an
                        # underlying framework.
                        raise ValueError('Allowlist entries marked '
                                         'temporary-usage must have a '
                                         f'"cleanup" bug: {allow}')
                elif reason == AllowedReason.STAGING:
                    pass
                    # FIXME: Disabled while allowlist entries are cleaned up,
                    # cf. rdar://170360205
                    # if not requires_sdk:
                    #     raise ValueError('Allowlist entries marked staging '
                    #                      'must have a "requires-sdk" clause '
                    #                      'that specifies which SDK(s) do not '
                    #                      'yet have the API avaiable: {allow}')
                elif reason != AllowedReason.LEGACY:
                    if not bugs.request:
                        raise ValueError('Allowlist entries must have a '
                                         f'"request" bug: {allow}')

                if entry:
                    raise ValueError('Unrecognized items in allowlist entry: '
                                     f'{entry}')

                # Validate that each section is a list (not a string, to avoid
                # treating each character as a separate declaration), and that
                # there are no repeats.
                for items, prevs in (
                    (syms, seen_syms),
                    (sels, seen_sels),
                    (clss, seen_clss),
                    # Repeats in different `requires` lists are allowed, though
                    # repeats in the same list should be detected.
                    (reqs, {}),
                ):
                    if isinstance(items, str):
                        raise ValueError(f'"{items}" in allowlist is a '
                                         'string, expected a list')
                    for item in items:
                        if (prev := prevs.get(item)) and prev.requires == reqs:
                            raise ValueError(f'"{item}" in "{bugs.request}" '
                                             'already mentioned in allowlist '
                                             f'at "{prev.bugs.request}".')
                        prevs[item] = allow
                entries.append(allow)
        guard_value = doc.pop('no-new-additions-guard', None)
        if doc:
            raise ValueError(f'Unrecognized items in allowlist: {doc.keys()}')
        cls._check_no_new_additions(entries, guard_value)
        return cls(entries)

    @staticmethod
    def _check_no_new_additions(entries: list[AllowedSPI],
                                guard_value: Any) -> None:
        if guard_value is None:
            return
        if not isinstance(guard_value, str):
            raise ValueError('no-new-additions-guard must be a string')
        guard = _NoNewAdditionsGuard.from_string(guard_value)
        missing = [label for entry in entries
                   for label, encodings in _canonical_declarations(entry)
                   if not any(encoding in guard for encoding in encodings)]
        if missing:
            raise ValueError(
                'This allowlist has a no-new-additions-guard, but these '
                'declarations are not in the guard:\n'
                + ''.join(f'    {label}\n' for label in missing)
                + 'Put new SPI usage in an allowlist without a guard, '
                'using a non-legacy entry that has a "request" bug.')

    @classmethod
    def from_file(cls, config_file: Path) -> AllowList:
        try:
            doc = tomllib.load(config_file.open('rb'))
        except tomllib.TOMLDecodeError as error:
            if sys.version_info < (3, 11):
                raise ValueError(f'{config_file}: error: decode failed') from error
            else:
                error.add_note(f'{config_file}: error: decode failed"')
                raise
        try:
            return cls.from_dict(doc)
        except ValueError as error:
            raise ValueError(f'{config_file}: error: {error}') from error
