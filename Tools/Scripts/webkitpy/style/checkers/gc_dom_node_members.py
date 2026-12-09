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
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
# "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
# LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
# A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
# OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
# LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
# DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""Strong node references in node-owned memory (GC DOM, phase3-spec section 8).

Nodes are garbage collected, so every Ref/RefPtr/CheckedPtr/CheckedRef to a node that is stored in
memory a node owns (the node itself, its rare data, helpers it owns by value, unique_ptr or Ref) is a pin
that keeps its target alive forever, and usually its owner too. Such members must say what they are:

  - NodeLink / NodeMemberMap / NodeMemberOrderedSet / GCMember / GCMemberVector:
    an edge the owner traces;
  - GCOwnedRef: a back-pointer to the owner, or to a node the owner already keeps;
  - WeakPtr / WeakRef / weak containers: a cache;
  - or an entry in the allowlist (Source/WebCore/dom/gc-dom-node-members-allowlist.txt) that names the
    form, for example "queue-pin" (released by a definite event) or "not-node-owned".

The scan is textual. It finds the node classes (everything derived from Node), then the classes that node
classes own (members by value, std::unique_ptr, UniqueRef, CompactUniquePtrTuple, Ref, RefPtr, and the
subclasses of owned classes), and reports every member of those classes whose type names a strong pointer
to a node class, TreeScope, EventTarget or ScriptExecutionContext.
"""

import collections
import os
import re


categories = {'runtime/gc-dom-node-member'}

CATEGORY = 'runtime/gc-dom-node-member'

ALLOWLIST_RELATIVE_PATH = os.path.join('dom', 'gc-dom-node-members-allowlist.txt')

# Types that may refer to a node without being a node class.
NODE_LIKE_TYPES = frozenset(('EventTarget', 'TreeScope', 'ScriptExecutionContext'))

# Strong pointer templates. Ref/RefPtr/CheckedPtr/CheckedRef to a node are pins.
_STRONG_RE = re.compile(r'\b(Ref|RefPtr|CheckedPtr|CheckedRef)\s*<\s*(?:const\s+)?(?:WebCore::)?(\w+)\s*[>,]')

# Templates through which a class owns another one.
_OWNING_RE = re.compile(r'\b(?:std::unique_ptr|unique_ptr|UniqueRef|CompactUniquePtrTuple|Ref|RefPtr|std::optional|Markable)'
                        r'\s*<\s*(?:const\s+)?(?:WebCore::)?((?:\w+::)*\w+)')

_CLASS_RE = re.compile(r'(?<![\w:])(class|struct)\s+((?:[A-Z_]+_EXPORT(?:_PRIVATE)?\s+|alignas\([^)]*\)\s+|WTF_\w+\s+)*)((?:\w+::)*\w+)'
                       r'(\s+final)?\s*(:[^{;()]*(?:\([^)]*\)[^{;()]*)*)?\{')

_ACCESS_RE = re.compile(r'\b(?:public|protected|private|virtual)\b')

_MEMBER_NAME_RE = re.compile(r'(?<![\w.>:])(m_\w+)\s*(?:\[[^\]]*\]\s*)?(?::\s*\d+\s*)?(?:\{|=|;|$|\bWTF_GUARDED_BY_LOCK|\bWTF_GUARDED_BY_CAPABILITY)')


def _strip_comments_and_strings(text):
    """Blank out comments, string and character literals, keeping newlines and offsets."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            j = text.find('\n', i)
            if j < 0:
                j = n
            out.append(' ' * (j - i))
            i = j
        elif c == '/' and i + 1 < n and text[i + 1] == '*':
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r'[^\n]', ' ', text[i:j]))
            i = j
        elif c == '"' or (c == "'" and not (i > 0 and (text[i - 1].isalnum()))):
            # Character literals; digit separators (1'000) are skipped by the isalnum test.
            j = i + 1
            while j < n and text[j] != c and text[j] != '\n':
                j += 2 if text[j] == '\\' else 1
            j = min(j + 1, n)
            out.append(c + re.sub(r'[^\n]', ' ', text[i + 1:j - 1]) + (c if j - 1 > i else ''))
            i = j
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def _strip_preprocessor(text):
    """Blank out preprocessor lines (and their continuations), keeping newlines."""
    lines = text.split('\n')
    continuing = False
    for index, line in enumerate(lines):
        if continuing or line.lstrip().startswith('#'):
            continuing = line.endswith('\\')
            lines[index] = ''
    return '\n'.join(lines)


_LEADING_MACROS_RE = re.compile(r'^(?:\s*[A-Z][A-Z0-9_]*\s*\([^()]*(?:\([^()]*\)[^()]*)*\))+\s*')


def _strip_template_arguments(text):
    result = []
    depth = 0
    for c in text:
        if c == '<':
            depth += 1
        elif c == '>':
            depth -= 1
        elif depth == 0:
            result.append(c)
    return ''.join(result)


def _split_top_level(text, separator=','):
    parts = []
    depth = 0
    current = []
    for c in text:
        if c in '<([':
            depth += 1
        elif c in '>)]':
            depth -= 1
        if c == separator and depth == 0:
            parts.append(''.join(current))
            current = []
        else:
            current.append(c)
    parts.append(''.join(current))
    return parts


def _base_names(base_clause):
    names = []
    if not base_clause:
        return names
    for part in _split_top_level(base_clause[1:]):
        part = _ACCESS_RE.sub(' ', part).strip()
        part = re.sub(r'<.*', '', part).strip()  # Drop template arguments.
        if not part:
            continue
        names.append(part.split('::')[-1])
    return names


Member = collections.namedtuple('Member', ['line', 'name', 'declaration'])
ClassInfo = collections.namedtuple('ClassInfo', ['name', 'path', 'line', 'bases', 'members'])
Hit = collections.namedtuple('Hit', ['kind', 'class_name', 'path', 'line', 'member', 'target', 'declaration', 'owner'])


def _members(body, first_line):
    """Members declared at the top level of a class body (nested bodies, function bodies and
    initializers are skipped)."""
    members = []
    depth = 0
    statement = []
    statement_line = None
    line = first_line
    for c in body:
        if c == '\n':
            line += 1
        if c == '{':
            depth += 1
            if depth == 1:
                statement.append('{')
            continue
        if c == '}':
            depth -= 1
            if depth == 0:
                statement.append('}')
                # A function body or a nested class ends the statement unless an initializer follows.
                text = ''.join(statement)
                if re.search(r'\)\s*(?:const\s*)?(?:final|override|noexcept|LIFETIME_BOUND|\s)*\{\}$', text.strip()) or re.search(r'\b(?:class|struct|union|enum)\b', text):
                    statement = []
                    statement_line = None
            continue
        if depth:
            continue
        if c in ';':
            text = ' '.join(''.join(statement).split())
            if statement_line is not None:
                members.append((statement_line, text))
            statement = []
            statement_line = None
            continue
        if c == ':' and re.search(r'\b(?:public|protected|private)\s*$', ''.join(statement)):
            statement = []
            statement_line = None
            continue
        if not c.isspace() and statement_line is None:
            statement_line = line
        statement.append(c)

    result = []
    for statement_line, text in members:
        text = _LEADING_MACROS_RE.sub('', text)
        if re.match(r'^(?:using|typedef|friend|static|template|return|enum|union)\b', text):
            continue
        text_without_initializer = re.sub(r'\{.*\}', '', text)
        match = None
        for match in _MEMBER_NAME_RE.finditer(text_without_initializer + ';'):
            pass
        if not match:
            continue
        type_part = _strip_template_arguments(text_without_initializer[:match.start(1)])
        if '(' in re.sub(r'\balignas\([^)]*\)', '', type_part):
            continue  # A function declaration, or a macro we do not understand.
        result.append(Member(statement_line, match.group(1), text))
    return result


def parse_source(path, text):
    """Returns ClassInfo records for the class definitions in one file."""
    cleaned = _strip_preprocessor(_strip_comments_and_strings(text))
    classes = []
    for match in _CLASS_RE.finditer(cleaned):
        name = match.group(3).split('::')[-1]
        body_start = match.end()
        depth = 1
        index = body_start
        length = len(cleaned)
        while index < length and depth:
            c = cleaned[index]
            if c == '{':
                depth += 1
            elif c == '}':
                depth -= 1
            index += 1
        body = cleaned[body_start:index - 1]
        first_line = cleaned.count('\n', 0, body_start) + 1
        classes.append(ClassInfo(name, path, cleaned.count('\n', 0, match.start()) + 1, _base_names(match.group(5)), _members(body, first_line)))
    return classes


class Model(object):
    """The class hierarchy and the node-owned closure of a source tree."""

    def __init__(self, classes):
        self.classes = collections.defaultdict(list)
        self.subclasses = collections.defaultdict(set)
        for info in classes:
            self.classes[info.name].append(info)
            for base in info.bases:
                self.subclasses[base].add(info.name)
        self.node_classes = self._descendants('Node')
        self.gc_classes = self._descendants('GCObject') | self._descendants('GCObjectAndCanMakeWeakPtr') | {'GCObject'}
        self.owned = self._owned_closure()

    def _descendants(self, root):
        result = set()
        queue = [root]
        while queue:
            name = queue.pop()
            if name in result:
                continue
            result.add(name)
            queue.extend(self.subclasses.get(name, ()))
        return result

    def _is_node_like(self, name):
        return name in self.node_classes or name in NODE_LIKE_TYPES

    def _owned_closure(self):
        owned = {}
        seen = set(self.node_classes)
        queue = sorted(self.node_classes)
        while queue:
            owner = queue.pop()
            for info in self.classes.get(owner, ()):
                for member in info.members:
                    candidates = [m.group(1) for m in _OWNING_RE.finditer(member.declaration)]
                    head = re.match(r'^(?:mutable\s+|const\s+)*(?:WebCore::)?((?:\w+::)*\w+)\s+\w', member.declaration)
                    if head:
                        candidates.append(head.group(1))
                    for candidate in candidates:
                        name = candidate.split('::')[-1]
                        if name in seen or self._is_node_like(name) or name in self.gc_classes or name not in self.classes:
                            continue
                        seen.add(name)
                        owned[name] = (owner, info.path, member.line, member.name)
                        queue.append(name)
                        # Subclasses of an owned class are owned through it (NodeRareData -> ElementRareData).
                        for subclass in self._descendants(name) - {name}:
                            if subclass not in seen and not self._is_node_like(subclass) and subclass not in self.gc_classes:
                                seen.add(subclass)
                                owned[subclass] = (owner, info.path, member.line, member.name)
                                queue.append(subclass)
        return owned

    def hits(self):
        result = []
        seen = set()
        for name in sorted(self.node_classes | set(self.owned)):
            kind = 'node' if name in self.node_classes else 'owned'
            owner = self.owned.get(name, ('',))[0]
            for info in self.classes.get(name, ()):
                for member in info.members:
                    for match in _STRONG_RE.finditer(member.declaration):
                        target = match.group(2)
                        if self._is_node_like(target):
                            if (name, member.name, info.path, member.line) in seen:
                                break
                            seen.add((name, member.name, info.path, member.line))
                            result.append(Hit(kind, name, info.path, member.line, member.name, target, member.declaration, owner))
                            break
        return result


def _source_files(root):
    for directory, subdirectories, files in os.walk(root):
        subdirectories[:] = [d for d in subdirectories if not d.startswith('.')]
        for file_name in files:
            if file_name.endswith(('.h', '.cpp', '.mm')):
                yield os.path.join(directory, file_name)


def build_model(webcore_root):
    classes = []
    for path in _source_files(webcore_root):
        with open(path, encoding='utf-8', errors='ignore') as file:
            text = file.read()
        if 'class' not in text and 'struct' not in text:
            continue
        classes.extend(parse_source(os.path.relpath(path, webcore_root), text))
    return Model(classes)


def parse_allowlist(lines):
    """Entries are "Class::m_member form [reason]". Returns {key: form}."""
    entries = {}
    for line in lines:
        line = line.split('#', 1)[0].strip()
        if not line:
            continue
        parts = line.split(None, 2)
        entries[parts[0]] = parts[1] if len(parts) > 1 else ''
    return entries


def load_allowlist(webcore_root):
    path = os.path.join(webcore_root, ALLOWLIST_RELATIVE_PATH)
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8') as file:
        return parse_allowlist(file.readlines())


def unexpected_hits(model, allowlist):
    return [hit for hit in model.hits() if '{}::{}'.format(hit.class_name, hit.member) not in allowlist]


def stale_allowlist_entries(model, allowlist):
    found = set('{}::{}'.format(hit.class_name, hit.member) for hit in model.hits())
    return sorted(key for key in allowlist if key not in found)


def message_for_hit(hit):
    where = 'a node class' if hit.kind == 'node' else 'memory owned by a node ({} owns {})'.format(hit.owner, hit.class_name)
    return ('{}::{} is a strong reference to {} in {}. It is a pin that keeps its target '
            '(and often its owner) alive. Use NodeLink/GCMember/GCMemberVector/NodeMemberMap/NodeMemberOrderedSet for an edge the owner traces, '
            'GCOwnedRef for a back-pointer to the owner, a weak pointer for a cache, or add it with its form to '
            'Source/WebCore/{}.'.format(hit.class_name, hit.member, hit.target, where, ALLOWLIST_RELATIVE_PATH))


_model_cache = {}


def _webcore_root_for(file_path):
    normalized = os.path.abspath(file_path).replace('\\', '/')
    marker = '/Source/WebCore/'
    index = normalized.find(marker)
    if index < 0:
        return None
    return normalized[:index + len(marker) - 1]


class GCDOMNodeMembersChecker(object):
    """check-webkit-style hook: flags changed lines in Source/WebCore that declare a strong node member in
    node-owned memory without an allowlist entry."""

    def __init__(self, file_path, handle_style_error, model_and_allowlist=None):
        self._file_path = file_path
        self._handle_style_error = handle_style_error
        self._model_and_allowlist = model_and_allowlist

    def _model(self):
        if self._model_and_allowlist:
            return self._model_and_allowlist
        root = _webcore_root_for(self._file_path)
        if not root or not os.path.isdir(root):
            return None
        if root not in _model_cache:
            _model_cache[root] = (build_model(root), load_allowlist(root))
        return _model_cache[root]

    def _relative_path(self, root):
        return os.path.relpath(os.path.abspath(self._file_path), root).replace('\\', '/')

    def check(self, lines, line_numbers=None):
        if not self._file_path.endswith(('.h', '.cpp', '.mm')):
            return
        if not self._model_and_allowlist and _webcore_root_for(self._file_path) is None:
            return
        # Only member declarations can be hits; skip the tree scan for files that have none on changed lines.
        candidates = [number for number, line in enumerate(lines, start=1) if (line_numbers is None or number in line_numbers) and 'm_' in line and _STRONG_RE.search(line)]
        if not candidates:
            return
        model_and_allowlist = self._model()
        if not model_and_allowlist:
            return
        model, allowlist = model_and_allowlist
        relative_path = self._file_path if self._model_and_allowlist else self._relative_path(_webcore_root_for(self._file_path))
        for hit in unexpected_hits(model, allowlist):
            if hit.path.replace('\\', '/') != relative_path:
                continue
            if line_numbers is not None and hit.line not in line_numbers:
                continue
            self._handle_style_error(hit.line, CATEGORY, 4, message_for_hit(hit))
