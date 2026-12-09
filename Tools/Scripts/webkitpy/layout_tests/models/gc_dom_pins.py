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

"""GC DOM pins in --world-leaks reports.

WebKitTestRunner's world-leak check runs a GC with the test page gone and lists the abandoned
documents. With GC DOM objects, it also lists every GC DOM object that is still pinned (a C++
Ref/RefPtr/CheckedPtr to it from outside the GC heap), one line per object, in the format of
Internals::gcDOMPinnedObjects():

    GC DOM PIN: <type> <pin count>

A pin that survives the end of every test retains its object, and everything that object traces,
which for nodes is the whole document. Some pins are legitimate queue pins: they are released by
an event that will definitely happen (delivery, the end of a scope, a rendering update, the end of a
navigation). Their types are listed in LayoutTests/gc-dom-allowed-pins.txt. A leaked document seen
together with a pin of any other type is a failure that a [ Leak ] expectation cannot hide: either the
pin is a bug, or its type belongs in the allowlist with a justification.

The check is by type, not by retention path: WebKitTestRunner does not know which pin retains which
document, so every non-allowed pin type present when a document leaked is reported against each
leaking test of that run.
"""

import fnmatch
import re

PIN_LINE_RE = re.compile(r'^GC DOM PIN: (\S+) (\d+)$')
ALLOWLIST_FILENAME = 'gc-dom-allowed-pins.txt'


class PinnedType(object):
    def __init__(self, type_name, objects=0, pins=0):
        self.type_name = type_name
        self.objects = objects
        self.pins = pins

    def __eq__(self, other):
        return isinstance(other, PinnedType) and (self.type_name, self.objects, self.pins) == (other.type_name, other.objects, other.pins)

    def __ne__(self, other):
        return not self == other

    def __repr__(self):
        return 'PinnedType(%r, objects=%d, pins=%d)' % (self.type_name, self.objects, self.pins)

    def __str__(self):
        return '%s (%d object%s, %d pin%s)' % (self.type_name, self.objects, '' if self.objects == 1 else 's', self.pins, '' if self.pins == 1 else 's')


def parse_pin_line(line):
    """Returns (type, pin count) for a 'GC DOM PIN: <type> <count>' line, else None."""
    m = PIN_LINE_RE.match(line.strip())
    if not m:
        return None
    return m.group(1), int(m.group(2))


def group_by_type(entries):
    """[(type, pin count)] -> {type: PinnedType}, one entry per pinned object in the input."""
    result = {}
    for type_name, pin_count in entries:
        grouped = result.setdefault(type_name, PinnedType(type_name))
        grouped.objects += 1
        grouped.pins += pin_count
    return result


class AllowedPin(object):
    def __init__(self, pattern, max_objects=None, line_number=None):
        self.pattern = pattern
        self.max_objects = max_objects
        self.line_number = line_number

    def matches(self, type_name):
        return fnmatch.fnmatchcase(type_name, self.pattern)


class PinAllowlist(object):
    """The allowed pin types.

    File format, one entry per line, '#' starts a comment:
        TypeName              any number of pinned objects of this type is allowed
        Prefix*Suffix         an fnmatch pattern over type names
        TypeName max=N        at most N pinned objects of this type
    The first entry that matches a type decides.
    """

    def __init__(self, entries=None):
        self.entries = entries or []

    @classmethod
    def parse(cls, text):
        entries = []
        errors = []
        for number, line in enumerate(text.splitlines(), 1):
            line = line.split('#', 1)[0].strip()
            if not line:
                continue
            words = line.split()
            max_objects = None
            for option in words[1:]:
                m = re.match(r'^max=(\d+)$', option)
                if m:
                    max_objects = int(m.group(1))
                else:
                    errors.append('line %d: unknown option "%s"' % (number, option))
            if not re.match(r'^[A-Za-z0-9_:*?\[\]]+$', words[0]):
                errors.append('line %d: bad type pattern "%s"' % (number, words[0]))
                continue
            entries.append(AllowedPin(words[0], max_objects, number))
        if errors:
            raise ValueError('bad GC DOM pin allowlist: ' + '; '.join(errors))
        return cls(entries)

    @classmethod
    def load(cls, filesystem, path):
        if not filesystem.exists(path):
            return cls()
        return cls.parse(filesystem.read_text_file(path))

    def classify(self, pinned_types):
        """{type: PinnedType} -> (allowed, disallowed), both sorted lists of PinnedType."""
        allowed, disallowed = [], []
        for type_name in sorted(pinned_types):
            pinned = pinned_types[type_name]
            entry = next((e for e in self.entries if e.matches(type_name)), None)
            if entry and (entry.max_objects is None or pinned.objects <= entry.max_objects):
                allowed.append(pinned)
            else:
                disallowed.append(pinned)
        return allowed, disallowed


def allowlist_path(port):
    return port.host.filesystem.join(port.layout_tests_dir(), ALLOWLIST_FILENAME)


def load_allowlist(port):
    return PinAllowlist.load(port.host.filesystem, allowlist_path(port))
