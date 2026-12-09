# Copyright (C) 2023 Apple Inc. All rights reserved.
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
# THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS "AS IS" AND
# ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
# WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS BE LIABLE FOR
# ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

from __future__ import annotations

import hashlib
import json
import sys
from typing import Any, Callable, Iterator, Sequence

from webkitcorepy import string_utils
from webkitflaskpy.database import Database

TaskFilter = Callable[[Any], object]


class IPCManager(object):
    DEFAULT_EXPIRATION = 10 * 60
    DEFAULT_TIMEOUT = 60
    RETRY = 3

    @classmethod
    def encode(cls, data: Any) -> tuple[str, str]:
        encoded = json.dumps(data, sort_keys=True)
        return hashlib.md5(string_utils.encode(encoded)).hexdigest(), encoded

    def __init__(self, *databases: Database) -> None:
        self.databases: Sequence[Database] = databases or [Database()]
        self.callbacks: dict[str, Callable[..., object]] = dict()

    def register(self, name: str, callback: Callable[..., object]) -> None:
        if not isinstance(name, str):
            raise ValueError('Name of registered callback must be a string')
        if not callable(callback):
            raise ValueError('Callback must be callable')
        self.callbacks[name] = callback

    def enqueue(self, name: str, *args: Any, **kwargs: Any) -> bool:
        expiration = kwargs.pop('ex', self.DEFAULT_EXPIRATION)
        retry = kwargs.pop('retry', self.RETRY)
        if name not in self.callbacks:
            raise ValueError("'{}' is not a registered callback".format(name))
        digest, encoded = self.encode([name, args, kwargs, retry, expiration])

        for database in self.databases:
            database.set(digest, encoded, ex=expiration)
        return True

    def dequeue(self, key: str, filter: TaskFilter | None = None, index: int | None = None, timeout: float | None = None) -> bool:
        timeout = timeout or self.DEFAULT_TIMEOUT
        if index is None:
            for i in range(len(self.databases)):
                result = self.dequeue(key, index=i, timeout=timeout)
                if result:
                    return result
            return False

        lock = self.databases[index].lock(name='lock_{}'.format(key), timeout=timeout, blocking_timeout=0.05)
        try:
            if not lock.acquire():
                return False
            raw = self.databases[index].get(key)
            if not raw:
                self.databases[index].delete(key)
                return False
            data = json.loads(raw)
            if filter and not filter(data):
                return False
            if len(data) != 5:
                self.databases[index].delete(key)
                return False
            name, args, kwargs, retry, expiration = data
            if name not in self.callbacks:
                self.databases[index].delete(key)
                return False

            if retry > 0:
                _, encoded = self.encode([name, args, kwargs, retry - 1, expiration])
                self.databases[index].set(key, encoded, ex=expiration)
            else:
                self.databases[index].delete(key)
            self.callbacks[name](*args, **kwargs)
            if retry > 0:
                self.databases[index].delete(key)
            return True
        except json.JSONDecodeError:
            sys.stderr.write(f"Failed to decode task {key} with content:\n")
            if isinstance(raw, bytes):
                sys.stderr.buffer.write(raw)
            sys.stderr.write('\n')
            return False
        finally:
            if lock.local.token is not None:
                lock.release()

    def dequeue_all(self, filter: TaskFilter | None = None, index: int | None = None) -> bool:
        result = False
        indecies = range(len(self.databases)) if index is None else [index]
        for i in indecies:
            for key in self.databases[i].scan_iter():
                decoded = key.decode()
                if decoded.startswith('lock_'):
                    continue
                result |= bool(self.dequeue(decoded, filter=filter, index=i))
        return result

    def tasks(self, filter: TaskFilter | None = None, index: int | None = None) -> Iterator[tuple[str, list[Any]]]:
        if index is None:
            for i in range(len(self.databases)):
                for task in self.tasks(filter=filter, index=i):
                    yield task
        else:
            for key in self.databases[index].scan_iter():
                decoded = key.decode()
                if decoded.startswith('lock_'):
                    continue
                raw = self.databases[index].get(decoded)
                if not raw:
                    continue
                try:
                    data = json.loads(raw)[:3]
                    if not filter or filter(data):
                        yield (decoded, data)
                except json.JSONDecodeError:
                    sys.stderr.write(f"Failed to decode task {decoded} with content:\n")
                    sys.stderr.buffer.write(raw)
                    sys.stderr.write('\n')
