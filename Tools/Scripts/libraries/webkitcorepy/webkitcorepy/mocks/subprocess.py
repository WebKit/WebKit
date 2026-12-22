# Copyright (C) 2020-2022 Apple Inc. All rights reserved.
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

import os
import re
import sys
from functools import cmp_to_key
from typing import Any, Callable, ClassVar, Sequence, cast
from unittest.mock import patch

from webkitcorepy import string_utils, unicode
from webkitcorepy.mocks import ContextStack


class ProcessCompletion(object):
    def __init__(self, returncode: int | None = None, stdout: str | bytes | None = None, stderr: str | bytes | None = None, elapsed: float | None = 0) -> None:
        self.returncode = 1 if returncode is None else returncode
        self.stdout = string_utils.encode(stdout) if stdout else b''
        self.stderr = string_utils.encode(stderr) if stderr else b''
        self.elapsed = elapsed


def _is_program_at_path(program: object, path: object) -> bool:
    """Whether `program`, as a command names it, runs the executable at `path`.

    A command can name an executable by its file name alone, and on Windows also without its .exe extension,
    as `git` runs C:\\Program Files\\Git\\cmd\\git.exe.
    """
    if not isinstance(path, str) or not isinstance(program, str):
        return False
    name = os.path.basename(path)
    if name == program:
        return True
    root, extension = os.path.splitext(name)
    return sys.platform.startswith('win') and extension.lower() == '.exe' and root == program


class Subprocess(ContextStack):
    """
    Organize ProcessCompletions so calls to subprocess functions will return a ProcessCompletion for
    a set of arguments or trigger a ProcessCompletion generator. mocks.Subprocess makes an attempt to
    prioritize CommandRoute objects for a given set of arguments such that the most specific applicable route
    is prefered.

    Example usage mocking a single command:
        with mocks.Subprocess(
            'ls', completion=mocks.ProcessCompletion(returncode=0, stdout='file1.txt\nfile2.txt\n'),
        ):
            result = run(['ls'], capture_output=True, encoding='utf-8')
            assert result.returncode == 0
            assert result.stdout == 'file1.txt\nfile2.txt\n'

    Example usage mocking a set of commands:
        with mocks.Subprocess(
            mocks.Subprocess.CommandRoute('command-a', 'argument', completion=mocks.ProcessCompletion(returncode=0)),
            mocks.Subprocess.CommandRoute('command-b', completion=mocks.ProcessCompletion(returncode=-1)),
        ):
            result = run(['command-a', 'argument'])
            assert result.returncode == 0

            result = run(['command-b'])
            assert result.returncode == -1
    """
    top: ClassVar[Subprocess | None] = None

    class CommandRoute(object):
        # Arguments may be strings, compiled regular expressions or None.
        def __init__(self, *args: Any, **kwargs: Any) -> None:
            completion = kwargs.pop('completion', ProcessCompletion())
            cwd = kwargs.pop('cwd', None)
            input = kwargs.pop('input', None)
            env = kwargs.pop('env', None)
            generator = kwargs.pop('generator', None)
            if kwargs.keys():
                raise TypeError('__init__() got an unexpected keyword argument {}'.format(next(iter(kwargs))))

            self.args: Sequence[Any]
            if isinstance(args, str) or isinstance(args, unicode):
                self.args = [args]
            elif not args:
                raise ValueError('Arguments must be provided to a CommandRoute')
            else:
                self.args = args

            self.generator: Callable[..., ProcessCompletion] = generator or (lambda *args, **kwargs: completion)
            self.cwd = cwd
            self.input = string_utils.encode(input) if input else None
            self.env = env

        def matches(self, *args: str, **kwargs: Any) -> bool:
            cwd = kwargs.pop('cwd', None)
            input = kwargs.pop('input', None)
            env = kwargs.pop('env', None)
            if kwargs.keys():
                raise TypeError('matches() got an unexpected keyword argument {}'.format(next(iter(kwargs))))

            if len(self.args) > len(args):
                return False

            for count in range(len(self.args)):
                if self.args[count] is None:
                    return False

                if self.args[count] == args[count]:
                    continue
                elif hasattr(self.args[count], 'match') and self.args[count].match(args[count]):
                    continue
                elif not count and _is_program_at_path(args[count], self.args[count]):
                    continue
                elif isinstance(self.args[count], str):
                    try:
                        if re.match(self.args[count], args[count]):
                            continue
                    except re.error:
                        return False
                return False

            if self.cwd is not None and cwd != self.cwd:
                return False
            if self.input is not None and input != self.input:
                return False
            if self.env is not None and env != self.env:
                return False
            return True

        def __call__(self, *args: str, **kwargs: Any) -> ProcessCompletion:
            cwd = kwargs.pop('cwd', None)
            input = kwargs.pop('input', None)
            env = kwargs.pop('env', dict())
            if kwargs.keys():
                raise TypeError('__call__() got an unexpected keyword argument {}'.format(next(iter(kwargs))))
            return self.generator(*args, cwd=cwd, input=input, env=env)

        @classmethod
        def compare(cls, a: Subprocess.CommandRoute, b: Subprocess.CommandRoute) -> int:
            for candidate in [
                len(b.args) - len(a.args),
                0 if type(a.cwd) == type(b.cwd) else -1 if a.cwd else 1,
                0 if type(a.input) == type(b.input) else -1 if a.input else 1,
            ]:
                if candidate:
                    return candidate
            return 0

    Route = CommandRoute

    @classmethod
    def completion_generator_for(cls, program: str) -> list[Subprocess.CommandRoute]:
        current = cls.top
        candidates = []
        while current:
            for completion in current.completions:
                if completion.args[0] == program or _is_program_at_path(program, completion.args[0]):
                    candidates.append(completion)
                if current.ordered:
                    break
            current = cast('Subprocess | None', current.previous)

        if candidates:
            return candidates

        raise FileNotFoundError("No such file or directory: '{path}': '{path}'".format(path=program))

    @classmethod
    def completion_for(cls, *args: str, **kwargs: Any) -> ProcessCompletion:
        candidates = [
            candidate for candidate in cls.completion_generator_for(args[0]) if candidate.matches(*args, **kwargs)
        ]
        if not candidates:
            raise AssertionError('Provided arguments to {} do not match a provided completion'.format(args[0]))

        completion = candidates[0]
        current = cls.top
        while current:
            if current.ordered and completion is current.completions[0]:
                current.completions.pop(0)
                break
            current = cast('Subprocess | None', current.previous)
        return completion(*args, **kwargs)

    def __init__(self, *args: Any, **kwargs: Any) -> None:
        if all([isinstance(arg, self.CommandRoute) for arg in args]):
            self.ordered: bool = kwargs.pop('ordered', False)
            if kwargs.keys():
                raise TypeError('__init__() got an unexpected keyword argument {}'.format(next(iter(kwargs))))
            self.completions: list[Subprocess.CommandRoute] = list(args) if self.ordered else sorted(args, key=cmp_to_key(self.CommandRoute.compare))
        elif any([isinstance(arg, self.CommandRoute) for arg in args]):
            raise TypeError('mocks.Subprocess arguments must be of a consistent type')
        else:
            self.ordered = False
            self.completions = [self.CommandRoute(*args, **kwargs)]

        super(Subprocess, self).__init__(cls=Subprocess)

        from webkitcorepy.mocks.popen import Popen
        self.patches.append(patch('subprocess.Popen', new=Popen))
