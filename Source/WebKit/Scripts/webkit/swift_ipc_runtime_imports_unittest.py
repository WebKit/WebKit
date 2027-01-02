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

"""Checks which modules the files of the Swift IPC runtime import.

Source/WebKit/Platform/IPC/Swift names no C or C++, except in its Interop folder: what the rest needs of C++ is
behind the protocols of IPCTransport.swift. No build checks that, as the files of both kinds compile in one module
with C++ interoperability, and no queue builds with ENABLE_SWIFT_IPC, so this test checks what each file imports.
That is the usual way in, not the only one: a file can use what another file of its module imports, and an import
written across lines, after a block comment or in backticks is not seen.
"""

import os
import re
import tempfile
import unittest

RUNTIME_DIRECTORY = os.path.abspath(os.path.join(
    os.path.dirname(os.path.abspath(__file__)), os.path.pardir, os.path.pardir, 'Platform', 'IPC', 'Swift'))

# The folder of the runtime's files that name C++, which may import anything.
INTEROP_DIRECTORY = 'Interop'

# What every other file of the runtime may import: modules with no C or C++ declarations of WebKit's.
ALLOWED_MODULES = frozenset(['Synchronization'])

_IMPORT = re.compile(
    r'\s*(?:@\w+(?:\([^)]*\))?\s+)*'
    r'(?:(?:public|package|internal|fileprivate|private)\s+)?'
    r'import\s+'
    r'(?:(?:typealias|struct|class|enum|protocol|let|var|func)\s+)?'
    r'(\w+)')


def imported_modules(source):
    """The modules that a Swift file imports, each with the number of its line. Comments do not count."""
    modules = []
    for number, line in enumerate(source.splitlines(), start=1):
        for statement in line.split('//')[0].split(';'):
            match = _IMPORT.match(statement)
            if match:
                modules.append((number, match.group(1)))
    return modules


def disallowed_imports(directory):
    """Each import of a module off the list by a Swift file under the directory, the Interop folder aside."""
    found = []
    for parent, subdirectories, names in os.walk(directory):
        if parent == directory and INTEROP_DIRECTORY in subdirectories:
            subdirectories.remove(INTEROP_DIRECTORY)
        for name in names:
            if not name.endswith('.swift'):
                continue
            path = os.path.join(parent, name)
            with open(path, encoding='utf-8') as file:
                for number, module in imported_modules(file.read()):
                    if module not in ALLOWED_MODULES:
                        found.append('%s:%d imports %s' % (os.path.relpath(path, directory), number, module))
    return sorted(found)


class ImportedModulesTest(unittest.TestCase):
    def test_forms_of_import(self):
        for line, module in [
            ('import wtf', 'wtf'),
            ('    import wtf', 'wtf'),
            ('private import CxxStdlib', 'CxxStdlib'),
            ('internal import WebKit_Internal', 'WebKit_Internal'),
            ('public import wtf.Core.text.WTFString', 'wtf'),
            ('import struct Foundation.URL', 'Foundation'),
            ('@testable import TestSwiftIPCRuntimeLibrary', 'TestSwiftIPCRuntimeLibrary'),
            ('@_spi(Private) @preconcurrency private import WebKit', 'WebKit'),
            ('import wtf // The module of WTF.String.', 'wtf'),
        ]:
            self.assertEqual(imported_modules(line), [(1, module)], line)

    def test_several_imports(self):
        self.assertEqual(
            imported_modules('import Synchronization\n\nprivate import CxxStdlib; import wtf\n'),
            [(1, 'Synchronization'), (3, 'CxxStdlib'), (3, 'wtf')])

    def test_what_is_not_an_import(self):
        for line in [
            '// import wtf',
            '    /// Files that import wtf see WTF.String.',
            '#if canImport(wtf)',
            'let important = importer.imports',
            'func importer() {}',
        ]:
            self.assertEqual(imported_modules(line), [], line)


class DisallowedImportsTest(unittest.TestCase):
    def test_a_tree_with_imports_off_the_list(self):
        with tempfile.TemporaryDirectory() as directory:
            for path, source in [
                ('Pure.swift', 'import Synchronization\n'),
                ('Leaky.swift', 'import Synchronization\nprivate import wtf\n'),
                ('Notes.txt', 'import wtf\n'),
                (os.path.join(INTEROP_DIRECTORY, 'Coder.swift'), 'import wtf\n'),
                (os.path.join('Nested', 'Leaky.swift'), 'import CxxStdlib\n'),
                # Only the runtime's own Interop folder is exempt.
                (os.path.join('Nested', INTEROP_DIRECTORY, 'Coder.swift'), 'import wtf\n'),
            ]:
                os.makedirs(os.path.dirname(os.path.join(directory, path)), exist_ok=True)
                with open(os.path.join(directory, path), 'w', encoding='utf-8') as file:
                    file.write(source)
            self.assertEqual(disallowed_imports(directory), [
                'Leaky.swift:2 imports wtf',
                '%s:1 imports wtf' % os.path.join('Nested', INTEROP_DIRECTORY, 'Coder.swift'),
                '%s:1 imports CxxStdlib' % os.path.join('Nested', 'Leaky.swift'),
            ])


class SwiftIPCRuntimeImportsTest(unittest.TestCase):
    def test_the_runtime_is_where_this_test_looks(self):
        # Moved or renamed folders would make the test below pass with nothing to check.
        self.assertTrue(os.path.isfile(os.path.join(RUNTIME_DIRECTORY, 'IPCTransport.swift')))
        self.assertTrue(os.path.isdir(os.path.join(RUNTIME_DIRECTORY, INTEROP_DIRECTORY)))

    def test_only_the_interop_folder_imports_other_modules(self):
        self.assertEqual(
            disallowed_imports(RUNTIME_DIRECTORY), [],
            'A file of Source/WebKit/Platform/IPC/Swift outside its %s folder may import only: %s. Code that names C++ '
            'belongs in that folder.' % (INTEROP_DIRECTORY, ', '.join(sorted(ALLOWED_MODULES))))


if __name__ == '__main__':
    unittest.main()
