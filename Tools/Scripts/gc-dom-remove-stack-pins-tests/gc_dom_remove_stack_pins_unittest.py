#!/usr/bin/env python3
#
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

"""Tests for Tools/Scripts/gc-dom-remove-stack-pins.

Run: python3 -I Tools/Scripts/gc-dom-remove-stack-pins-tests/gc_dom_remove_stack_pins_unittest.py

The corpus test compiles corpus.cpp against the WTF headers of a build (GC_DOM_WTF_INCLUDE, default
WebKitBuild/cmake-mac/Release/usr/local/include) and WebCore's bindings/js/GCKeepAlive.h and GCObject.h, and is
skipped when the WTF headers are missing. It checks every `// EXPECT:` / `// EXPECT-SKIP:` marker against the
tool's results, compares the rewritten file with corpus-expected.cpp, and compiles the rewritten file. Set GC_DOM_UPDATE_EXPECTED=1 to regenerate
corpus-expected.cpp (review the diff).
"""

import importlib.machinery
import importlib.util
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, '..', 'gc-dom-remove-stack-pins')
CHECKOUT = os.path.abspath(os.path.join(HERE, '..', '..', '..'))


def load_tool():
    loader = importlib.machinery.SourceFileLoader('gc_dom_remove_stack_pins', SCRIPT)
    spec = importlib.util.spec_from_loader(loader.name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


tool = load_tool()


def wtf_include_dir():
    path = os.environ.get('GC_DOM_WTF_INCLUDE') or os.path.join(CHECKOUT, 'WebKitBuild', 'cmake-mac', 'Release', 'usr', 'local', 'include')
    return path if os.path.exists(os.path.join(path, 'wtf', 'Ref.h')) else None


# The WebCore headers the rewritten corpus uses, as <WebCore/...>.
WEBCORE_HEADERS = ('bindings/js/GCKeepAlive.h', 'bindings/js/GCObject.h')


def webcore_include_dir(directory):
    path = os.path.join(directory, 'webcore-include')
    os.makedirs(os.path.join(path, 'WebCore'), exist_ok=True)
    for header in WEBCORE_HEADERS:
        link = os.path.join(path, 'WebCore', os.path.basename(header))
        if not os.path.exists(link):
            os.symlink(os.path.join(CHECKOUT, 'Source', 'WebCore', header), link)
    return path


def compile_arguments(include_dir, source):
    arguments = ['clang++', '-std=c++23', '-DNDEBUG', '-DRELEASE_WITHOUT_OPTIMIZATIONS', '-DWEBCORE_EXPORT=', '-I' + include_dir,
                 '-I' + webcore_include_dir(os.path.dirname(source))]
    try:
        sdk = subprocess.check_output(['xcrun', '--show-sdk-path'], text=True).strip()
        arguments += ['-isysroot', sdk]
    except (OSError, subprocess.CalledProcessError):
        pass
    return arguments + ['-c', source, '-o', source + '.o']


class PatchTest(unittest.TestCase):
    def test_if_constexpr_requires(self):
        text = 'void f() {\n    if constexpr (requires (const T& t) { { t.x() } -> std::same_as<bool>; })\n        g();\n}\n'
        patched = tool.patch_compound_requirements(text)
        self.assertEqual(len(patched), len(text))
        self.assertIn('{   t.x()                        ; }', patched)
        self.assertEqual(patched.count('\n'), text.count('\n'))

    def test_concepts_are_untouched(self):
        text = 'template<typename T> concept C = A<T> && requires (T t) {\n    { t.x() } -> std::same_as<bool>;\n};\n'
        self.assertIsNone(tool.patch_compound_requirements(text))

    def test_requires_clause_is_untouched(self):
        text = 'template<typename T> requires requires (T t) { { t.x() } -> std::same_as<bool>; } void f();\n'
        self.assertIsNone(tool.patch_compound_requirements(text))


class SmartTypeTest(unittest.TestCase):
    def test_smart_type(self):
        self.assertEqual(tool.smart_type('WTF::Ref<WebCore::Element>'), ('Ref', 'WebCore::Element', False, False))
        self.assertEqual(tool.smart_type('WTF::RefPtr<const WebCore::Node>'), ('RefPtr', 'WebCore::Node', True, False))
        self.assertEqual(tool.smart_type('Ref<WebCore::Element, WTF::RawPtrTraits<WebCore::Element>, WTF::DefaultRefDerefTraits<WebCore::Element>> [[clang::annotate_type(...)]]')[:2], ('Ref', 'WebCore::Element'))
        self.assertIsNone(tool.smart_type('WTF::Ref<WebCore::Element, CustomTraits>'))
        self.assertIsNone(tool.smart_type('WTF::Vector<WTF::Ref<WebCore::Element>>'))


@unittest.skipUnless(wtf_include_dir(), 'needs the WTF headers of a build (GC_DOM_WTF_INCLUDE)')
class CorpusTest(unittest.TestCase):
    maxDiff = None

    def setUp(self):
        self.directory = tempfile.mkdtemp(prefix='gc-dom-remove-stack-pins-test-')
        self.source = os.path.join(self.directory, 'corpus.cpp')
        shutil.copy(os.path.join(HERE, 'corpus.cpp'), self.source)
        self.compile_commands = os.path.join(self.directory, 'compile_commands.json')
        with open(self.compile_commands, 'w') as file:
            json.dump([{'directory': self.directory, 'file': self.source, 'arguments': compile_arguments(wtf_include_dir(), self.source)}], file)

    def tearDown(self):
        shutil.rmtree(self.directory, ignore_errors=True)

    def run_tool(self, *extra):
        report = os.path.join(self.directory, 'report.txt')
        results = os.path.join(self.directory, 'results.json')
        status = tool.main(['--root', self.directory, '--compile-commands', self.compile_commands, '--dir', '.', '--jobs', '1',
                            '--report', report, '--json', results, '--work-dir', os.path.join(self.directory, 'work')] + list(extra))
        with open(results) as file:
            data = json.load(file)
        with open(report) as file:
            report_text = file.read()
        self.assertEqual(status, 0, report_text)
        return data, report_text

    def expectations(self, without_r7=False):
        expected = {}
        with open(os.path.join(HERE, 'corpus.cpp')) as file:
            for number, line in enumerate(file, 1):
                match = re.search(r'// EXPECT(-SKIP)?: ([\w:.-]+)(?: else ([\w:.-]+))?\s*$', line)
                if not match:
                    continue
                if without_r7 and match.group(3):
                    expected[number] = ('skip', match.group(3))
                else:
                    expected[number] = ('skip' if match.group(1) else 'rewrite', match.group(2))
        return expected

    def check_expectations(self, data, expectations):
        sites = data['sites']
        converted = set(data['converted'])
        by_line = {}
        for key, site in sites.items():
            by_line.setdefault(site['line'], []).append((key in converted, site))
        failures = []
        for line, (expectation, value) in sorted(expectations.items()):
            found = by_line.get(line, [])
            if expectation == 'rewrite':
                if not any(ok and site['rule'] == value for ok, site in found):
                    failures.append('line %d: expected a %s rewrite, got %s' % (line, value, [(site['rule'], ok, site['reasons']) for ok, site in found]))
            else:
                if not any(not ok and value in site['reasons'] for ok, site in found):
                    failures.append('line %d: expected a skip for %s, got %s' % (line, value, [(site['rule'], ok, site['reasons']) for ok, site in found]))
        for line, found in sorted(by_line.items()):
            if line not in expectations and any(ok for ok, site in found):
                failures.append('line %d: unexpected rewrite %s' % (line, [site['what'] for ok, site in found if ok]))
        return failures

    def test_corpus(self):
        data, report = self.run_tool('--dry-run')
        self.assertEqual(self.check_expectations(data, self.expectations()), [], report)

        self.run_tool()
        with open(self.source) as file:
            rewritten = file.read()
        expected_path = os.path.join(HERE, 'corpus-expected.cpp')
        if os.environ.get('GC_DOM_UPDATE_EXPECTED'):
            with open(expected_path, 'w') as file:
                file.write(rewritten)
        with open(expected_path) as file:
            self.assertEqual(rewritten, file.read())

        arguments = compile_arguments(wtf_include_dir(), self.source)
        arguments[arguments.index('-c')] = '-fsyntax-only'
        del arguments[arguments.index('-o'):arguments.index('-o') + 2]
        compiled = subprocess.run(arguments + ['-Werror', '-Wall', '-Wno-unused-function'], capture_output=True, text=True)
        self.assertEqual(compiled.returncode, 0, compiled.stderr)

    def test_without_r7(self):
        data, report = self.run_tool('--dry-run', '--rules', ','.join(rule for rule in tool.ALL_RULES if rule != 'R7'))
        self.assertEqual(self.check_expectations(data, self.expectations(without_r7=True)), [], report)
        self.assertNotIn('R7', set(data['sites'][key]['rule'] for key in data['converted']))

    def test_rules_option(self):
        data, report = self.run_tool('--dry-run', '--rules', 'R2')
        rules = set(data['sites'][key]['rule'] for key in data['converted'])
        self.assertEqual(rules, {'R2'})


if __name__ == '__main__':
    unittest.main()
