# Copyright (C) 2021, 2022 Apple Inc. All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
# 1.  Redistributions of source code must retain the above copyright
#    notice, this list of conditions and the following disclaimer.
# 2.  Redistributions in binary form must reproduce the above copyright
#    notice, this list of conditions and the following disclaimer in the
#    documentation and/or other materials provided with the distribution.
#
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS'' AND ANY
# EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR ANY
# DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
# (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
# LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
# ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
# SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

import io
import logging
import sys
import typing
import unittest
from unittest.mock import patch

from webkitcorepy import OutputCapture, Terminal, mocks


class TerminalTests(unittest.TestCase):
    def test_choose_basic(self):
        with mocks.Terminal.input('y'), OutputCapture() as captured:
            self.assertEqual('Yes', Terminal.choose('Continue'))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No): \n')

        with mocks.Terminal.input('n'), OutputCapture() as captured:
            self.assertEqual('No', Terminal.choose('Continue'))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No): \n')

        with mocks.Terminal.input('huh', 'y'), OutputCapture() as captured:
            self.assertEqual('Yes', Terminal.choose('Continue'))
        self.assertEqual(captured.stdout.getvalue(), "Continue (Yes/No): \n'huh' is not an option\nContinue (Yes/No): \n")

    def test_choose_strict(self):
        with mocks.Terminal.input('Yes'), OutputCapture() as captured:
            self.assertEqual('Yes', Terminal.choose('Continue', strict=True))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No): \n')

        with mocks.Terminal.input('No'), OutputCapture() as captured:
            self.assertEqual('No', Terminal.choose('Continue', strict=True))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No): \n')

        with mocks.Terminal.input('n', 'Yes'), OutputCapture() as captured:
            self.assertEqual('Yes', Terminal.choose('Continue', strict=True))
        self.assertEqual(captured.stdout.getvalue(), "Continue (Yes/No): \n'n' is not an option\nContinue (Yes/No): \n")

        with mocks.Terminal.input('y', 'No'), OutputCapture() as captured:
            self.assertEqual('No', Terminal.choose('Continue', strict=True))
        self.assertEqual(captured.stdout.getvalue(), "Continue (Yes/No): \n'y' is not an option\nContinue (Yes/No): \n")

    def test_choose_default(self):
        with mocks.Terminal.input('y'), OutputCapture() as captured:
            self.assertEqual('Yes', Terminal.choose('Continue', default='Other'))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No): \n')

        with mocks.Terminal.input('n'), OutputCapture() as captured:
            self.assertEqual('No', Terminal.choose('Continue', default='Other'))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No): \n')

        with mocks.Terminal.input('huh'), OutputCapture() as captured:
            self.assertEqual('Other', Terminal.choose('Continue', default='Other'))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No): \n')

    def test_choose_triple(self):
        with mocks.Terminal.input('y'), OutputCapture() as captured:
            self.assertEqual('Yes', Terminal.choose('Continue', options=('Yes', 'No', 'Maybe')))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No/Maybe): \n')

        with mocks.Terminal.input('n'), OutputCapture() as captured:
            self.assertEqual('No', Terminal.choose('Continue', options=('Yes', 'No', 'Maybe')))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No/Maybe): \n')

        with mocks.Terminal.input('may'), OutputCapture() as captured:
            self.assertEqual('Maybe', Terminal.choose('Continue', options=('Yes', 'No', 'Maybe')))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/No/Maybe): \n')

        with mocks.Terminal.input('huh'), OutputCapture() as captured:
            self.assertEqual('No', Terminal.choose('Continue', options=('Yes', 'No', 'Maybe'), default='No'))
        self.assertEqual(captured.stdout.getvalue(), 'Continue (Yes/[No]/Maybe): \n')

    def test_choose_number(self):
        with mocks.Terminal.input('2'), OutputCapture() as captured:
            self.assertEqual('Beta', Terminal.choose('Pick', options=('Alpha', 'Beta', 'Charlie', 'Delta'), numbered=True))
        self.assertEqual(captured.stdout.getvalue(), 'Pick:\n    1) Alpha\n    2) Beta\n    3) Charlie\n    4) Delta\n: \n')

    def test_interrupt(self):
        def do_interrupt(output):
            print(output)
            raise KeyboardInterrupt

        mocked = patch('builtins.input', new=do_interrupt)

        with OutputCapture() as captured, self.assertRaises(SystemExit) as caught, mocked:
            Terminal.choose('Continue')

        self.assertEqual(caught.exception.code, 1)
        self.assertEqual(captured.stderr.getvalue(), '\nUser interrupted program\n')

    def test_interrupt_decorator(self):
        with OutputCapture() as captured, self.assertRaises(SystemExit) as caught:
            with Terminal.disable_keyboard_interrupt_stacktracktrace(logging.root.level - 1):
                raise KeyboardInterrupt
        self.assertEqual(caught.exception.code, 1)
        self.assertEqual(captured.stderr.getvalue(), '\nUser interrupted program\n')

        with self.assertRaises(KeyboardInterrupt):
            with Terminal.disable_keyboard_interrupt_stacktracktrace(logging.root.level):
                raise KeyboardInterrupt

    def test_assert_writeable_stream(self):
        for file_like in (
            io.BytesIO(),
            io.StringIO(),
            sys.stdout,
            sys.stderr,
        ):
            Terminal.assert_writeable_stream(file_like)

        for file_like in (
            sys.stdin,
            typing.IO(),
        ):
            with self.assertRaises(ValueError):
                Terminal.assert_writeable_stream(file_like)

    def test_override_atty(self):
        for file_like in (
            io.BytesIO(),
            io.StringIO(),
            sys.stdin,
            sys.stdout,
            sys.stderr,
            typing.IO(),
        ):
            original = Terminal.isatty(file_like)

            with Terminal.override_atty(file_like, isatty=False):
                self.assertFalse(Terminal.isatty(file_like))

            self.assertEqual(original, Terminal.isatty(file_like))

            with Terminal.override_atty(file_like, isatty=True):
                self.assertTrue(Terminal.isatty(file_like))

            self.assertEqual(original, Terminal.isatty(file_like))

    def test_open_url_no_browser(self):
        with OutputCapture() as captured, Terminal.override_atty(sys.stdout, isatty=True), patch('webbrowser.open', return_value=False):
            self.assertFalse(Terminal.open_url('https://example.com'))
        self.assertEqual(captured.stderr.getvalue(), "Failed to open 'https://example.com' in the browser, continuing\n")

    def test_open_url_browser(self):
        with OutputCapture() as captured, Terminal.override_atty(sys.stdout, isatty=True), patch('webbrowser.open', return_value=True) as open_mock:
            self.assertTrue(Terminal.open_url('https://example.com'))
        open_mock.assert_called_once_with('https://example.com')
        self.assertEqual(captured.stderr.getvalue(), '')

    def test_background_colors(self):
        self.assertEqual(Terminal.Text.red, '\033[31m')
        self.assertEqual(Terminal.Text.redBackground, '\033[41m')
        self.assertEqual(Terminal.Text.backgroundColors, [
            Terminal.Text.blackBackground, Terminal.Text.redBackground,
            Terminal.Text.greenBackground, Terminal.Text.yellowBackground,
            Terminal.Text.blueBackground, Terminal.Text.magentaBackground,
            Terminal.Text.cyanBackground, Terminal.Text.whiteBackground,
        ])


class SpinnerTests(unittest.TestCase):
    def test_not_a_terminal(self):
        stream = io.StringIO()
        spinner = Terminal.Spinner('Waiting', file=stream)
        spinner.start()
        spinner.stop()
        self.assertEqual('Waiting \u2714\n', stream.getvalue())

    def test_failed(self):
        stream = io.StringIO()
        spinner = Terminal.Spinner('Waiting', file=stream)
        spinner.start()
        spinner.stop(succeeded=False)
        spinner.stop()  # Only the first stop counts.
        self.assertEqual('Waiting \u2718\n', stream.getvalue())

    def test_terminal(self):
        stream = io.StringIO()
        with Terminal.override_atty(stream), patch.object(Terminal.Spinner, 'INTERVAL', 0.01):
            spinner = Terminal.Spinner('Waiting', file=stream)
            spinner.start()
            while stream.getvalue().count('\b') < 3:
                pass
            spinner.stop()
        output = stream.getvalue()
        self.assertTrue(output.startswith('Waiting ' + Terminal.Spinner.FRAMES[:1] + '\b' + Terminal.Spinner.FRAMES[1]), repr(output))
        self.assertTrue(output.endswith('\b\u2714\n'), repr(output))

    def test_ascii(self):
        stream = io.TextIOWrapper(io.BytesIO(), encoding='ascii')
        spinner = Terminal.Spinner('Waiting', file=stream)
        spinner.start()
        spinner.stop()
        stream.seek(0)
        self.assertEqual('Waiting done\n', stream.read())
