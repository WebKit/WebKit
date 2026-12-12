# Copyright (C) 2021-2024 Apple Inc. All rights reserved.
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

from __future__ import annotations

import contextlib
import io
import logging
import shutil
import sys
import threading
import webbrowser
from typing import IO, Any, Callable, Iterator, Sequence

if not sys.platform.startswith('win'):
    import readline

from webkitcorepy import Timer, run


class Terminal(object):
    _atty_overrides: dict[int | str, bool] = {}
    colors = True
    URL_PREFIXES = ('file://', 'http://', 'https://', 'radar://', 'rdar://')
    RING_INTERVAL = 30

    @classmethod
    def input(cls, *args: Any, **kwargs: Any) -> str:
        alert_after = kwargs.pop('alert_after', None)

        try:
            if alert_after and cls.isatty(sys.stdout):
                with Timer(alert_after, lambda: cls.ring(sys.stdout)):
                    return input(*args, **kwargs)
            else:
                return input(*args, **kwargs)
        except KeyboardInterrupt:
            sys.stderr.write('\nUser interrupted program\n')
            sys.exit(1)

    @classmethod
    def ring(cls, file: IO[str] | None = sys.stdout) -> None:
        if file:
            file.write('\a')
            file.flush()

    @classmethod
    def size(cls) -> list[int] | tuple[None, None]:
        cmd = run(['stty', 'size'], capture_output=True, encoding='utf-8')
        if cmd.returncode:
            return None, None
        try:
            return [int(value) for value in cmd.stdout.strip().split(' ')]
        except ValueError:
            return None, None

    @classmethod
    def choose(
        cls, prompt: str, options: Sequence[str] | None = None, default: str | None = None,
        strict: bool = False, numbered: bool = False, alert_after: float | None = RING_INTERVAL,
    ) -> str:
        options = options or ('Yes', 'No')

        response: str | None = None
        while response is None:
            if numbered:
                numbered_options = [
                    ('{}) [{}]' if options[i] == default else '{}) {}').format( i + 1, options[i])
                    for i in range(len(options))
                ]
                sys.stdout.write('{}:\n    {}\n'.format(prompt, '\n    '.join(numbered_options)))
            else:
                sys.stdout.write('{} ({})'.format(prompt, '/'.join([
                    '[{}]'.format(option) if option == default else option for option in options
                ])))
            sys.stdout.flush()
            response = cls.input(': ', alert_after=alert_after)

            if numbered and response.isdigit():
                index = int(response) - 1
                if index >= 0 and index < len(options):
                    response = options[index]

            if not strict and len(response) > 0:
                for option in options:
                    if option.lower().startswith(response.lower()):
                        response = option
                        break

            if response not in options:
                if not default:
                    print("'{}' is not an option".format(response))
                response = default

        return response

    @classmethod
    def assert_writeable_stream(cls, target: Any) -> None:
        file_like_object = (
            hasattr(target, 'read') and callable(target.read)
            or hasattr(target, 'write') and callable(target.write)
        )
        if not file_like_object:
            raise ValueError('{} is not an IO object'.format(target))

        try:
            file_like_appears_writable = (
                (target.writable() or target.mode and 'w' in target.mode)
                and hasattr(target, 'write') and callable(target.write)
            )
        except (io.UnsupportedOperation, AttributeError):
            file_like_appears_writable = False

        if not file_like_appears_writable:
            raise ValueError('{} is an IO object, but is not writable'.format(target))

    @classmethod
    def supports_color(cls, file: Any) -> bool:
        if not cls.colors:
            return False
        return cls.isatty(file)

    @classmethod
    def isatty(cls, file: Any) -> bool:
        result: bool
        try:
            result = cls._atty_overrides.get(file.fileno(), file.isatty())
        except (io.UnsupportedOperation, AttributeError):
            result = cls._atty_overrides.get(str(file), file.isatty())
        return result

    @classmethod
    @contextlib.contextmanager
    def override_atty(cls, target: Any, isatty: bool = True) -> Iterator[None]:
        file_like_object = (
            hasattr(target, 'read') and callable(target.read)
            or hasattr(target, 'write') and callable(target.write)
        )
        if not file_like_object:
            raise ValueError('{} is not an IO object'.format(target))

        key: int | str
        try:
            key = target.fileno()
        except (io.UnsupportedOperation, AttributeError):
            key = str(target)

        previous = cls._atty_overrides.get(key)
        cls._atty_overrides[key] = isatty

        try:
            yield
        finally:
            if previous is None:
                del cls._atty_overrides[key]
            else:
                cls._atty_overrides[key] = previous

    @classmethod
    @contextlib.contextmanager
    def disable_keyboard_interrupt_stacktracktrace(cls, logging_level: int = logging.INFO) -> Iterator[None]:
        try:
            yield
        except KeyboardInterrupt:
            if logging.root.level <= logging_level:
                raise
            sys.stderr.write('\nUser interrupted program\n')
            sys.exit(1)

    @classmethod
    def open_url(cls, url: str, prompt: str | None = None, alert_after: float | None = RING_INTERVAL) -> bool:
        if all(not url.startswith(prefix) for prefix in cls.URL_PREFIXES):
            sys.stderr.write("'{}' is not a valid URL\n")
            return False
        if not cls.isatty(sys.stdout):
            return False

        if prompt:
            try:
                cls.input(prompt, alert_after=alert_after)
            except SystemExit:
                sys.stderr.write('User aborted URL open\n')
                return False

        if (url.startswith('http://') or url.startswith('https://')):
            # webbrowser.open returns False, rather than raising, when no usable browser is found (common on headless systems)
            try:
                if webbrowser.open(url):
                    return True
            except webbrowser.Error:
                pass
            sys.stderr.write("Failed to open '{}' in the browser, continuing\n".format(url))
            return False
        else:
            if sys.platform.startswith('win'):
                process = run(['explorer', url])
            else:
                # TODO: Use shutil directly when Python 2.7 is removed
                if sys.platform.startswith('linux') and shutil.which('xdg-open'):
                    process = run(['xdg-open', url])
                else:
                    process = run(['open', url])
            return True if process.returncode == 0 else False

    class Spinner(object):
        """Rotating dots after a message while waiting for something, replaced with a check or a cross once it's done.

        Only animates on a terminal. Elsewhere, the message is followed by the mark once it's done.
        """

        FRAMES = '\u280b\u2819\u2839\u2838\u283c\u2834\u2826\u2827\u2807\u280f'  # Rotating braille dots.
        SUCCEEDED = '\u2714'  # Heavy check mark.
        FAILED = '\u2718'  # Heavy ballot X.
        ASCII = ('|/-\\', 'done', 'failed')
        INTERVAL = 0.1

        def __init__(self, message: str, file: IO[str] | None = None) -> None:
            self.message = message
            self.file = file or sys.stderr
            try:
                (self.FRAMES + self.SUCCEEDED + self.FAILED).encode(getattr(self.file, 'encoding', None) or 'utf-8')
                self.frames, self.succeeded, self.failed = self.FRAMES, self.SUCCEEDED, self.FAILED
            except (LookupError, UnicodeEncodeError):
                self.frames, self.succeeded, self.failed = self.ASCII
            self._done = threading.Event()
            self._thread: threading.Thread | None = None

        def start(self) -> None:
            self.file.write(self.message + ' ')
            if Terminal.isatty(self.file):
                self.file.write(self.frames[0])
                self._thread = threading.Thread(target=self._spin, daemon=True)
                self._thread.start()
            self.file.flush()

        def _spin(self) -> None:
            frame = 1
            while not self._done.wait(self.INTERVAL):
                self.file.write('\b' * len(self.frames[0]) + self.frames[frame % len(self.frames)])
                self.file.flush()
                frame += 1

        def stop(self, succeeded: bool = True) -> None:
            if self._done.is_set():
                return
            self._done.set()
            if self._thread:
                self._thread.join()
                self.file.write('\b' * len(self.frames[0]))
            self.file.write('{}\n'.format(self.succeeded if succeeded else self.failed))
            self.file.flush()

    class Text(object):
        value: Callable[[int], str] = lambda value: '\033[{}m'.format(value)

        reset = value(0)

        styles = [value(1), value(4), value(5), value(8)]
        bold, underline, blink, concealed = styles

        colors = [value(30), value(31), value(32), value(33), value(34), value(35), value(36), value(37)]
        black, red, green, yellow, blue, magenta, cyan, white = colors

        backgroundColors = [value(40), value(41), value(42), value(43), value(44), value(45), value(46), value(47)]
        blackBackground, redBackground, greenBackground, yellowBackground, blueBackground, magentaBackground, cyanBackground, whiteBackground = backgroundColors

    class Style(object):
        top: dict[int, Terminal.Style] = {}
        _disabled: set[int] = set()
        _is_styled: set[int] = set()

        @classmethod
        def enabled(cls, file: Any) -> bool:
            Terminal.assert_writeable_stream(file)

            try:
                if not Terminal.supports_color(file) or not file.fileno():
                    return False
            except (io.UnsupportedOperation, AttributeError):
                return False
            return file.fileno() not in cls._disabled

        @classmethod
        def disable(cls, file: Any) -> None:
            Terminal.assert_writeable_stream(file)
            if not cls.enabled(file):
                return
            cls._disabled.add(file.fileno())
            Terminal.Style().set(file)

        @classmethod
        def enable(cls, file: Any) -> None:
            Terminal.assert_writeable_stream(file)
            if cls.enabled(file):
                return

            cls._disabled.discard(file.fileno())
            top = cls.top.get(file.fileno())
            if top:
                top.set(file)

        @classmethod
        def is_styled(cls, file: Any) -> bool:
            try:
                is_styled: bool = file.fileno() in cls._is_styled
                return is_styled
            except (io.UnsupportedOperation, AttributeError):
                return False

        def __init__(self, style: str | None = None, color: str | None = None, backgroundColor: str | None = None) -> None:
            if style and style not in Terminal.Text.styles:
                raise ValueError('{} is not a recognized terminal text style'.format(style))
            self.style = style

            if color and color not in Terminal.Text.colors:
                raise ValueError('{} is not a recognized terminal color'.format(color))
            self.color = color

            if backgroundColor and backgroundColor not in Terminal.Text.backgroundColors:
                raise ValueError('{} is not a recognized terminal background color'.format(backgroundColor))
            self.backgroundColor = backgroundColor

        def __repr__(self) -> str:
            result = Terminal.Text.reset
            if self.style:
                result += self.style
            if self.color:
                result += self.color
            if self.backgroundColor:
                result += self.backgroundColor
            return result

        def set(self, file: Any) -> None:
            Terminal.assert_writeable_stream(file)
            will_style = True
            if not self.style and not self.color and not self.backgroundColor:
                will_style = False
            elif not self.enabled(file):
                will_style = False

            if will_style:
                self._is_styled.add(file.fileno())
                file.write(str(self))
                return

            if self.is_styled(file):
                file.write(Terminal.Text.reset)
            try:
                self._is_styled.discard(file.fileno())
            except (io.UnsupportedOperation, AttributeError):
                pass

        @contextlib.contextmanager
        def apply(self, target: Any) -> Iterator[None]:
            Terminal.assert_writeable_stream(target)
            try:
                previous = self.top.get(target.fileno())
            except (io.UnsupportedOperation, AttributeError):
                try:
                    yield
                except Exception:
                    pass
                return

            self.top[target.fileno()] = self
            self.set(target)

            try:
                yield
            finally:
                if previous:
                    previous.set(target)
                    self.top[target.fileno()] = previous
                else:
                    Terminal.Style().set(target)
                    del self.top[target.fileno()]
