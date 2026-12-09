# Copyright (C) 2021 Apple Inc. All rights reserved.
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

from typing import Any, Iterator

from webkitcorepy import Environment


class Database(object):
    _instance: Database | None = None
    HOST_ENV = 'REDIS_HOST'
    PASSWORD_ENV = 'REDIS_PASSWORD'
    EXPIRATION_ENV = 'REDIS_DEFAULT_EXPIRATION'
    DEFAULT_EXPIRATION = 60 * 60 * 24

    @classmethod
    def instance(cls, **kwargs: Any) -> Database:
        if not cls._instance:
            cls._instance = cls(**kwargs)
        return cls._instance

    def __init__(
        self,
        host: str | None = None,
        password: str | None = None,
        partition: str | None = None,
        default_expiration: int | str | None = None,
    ) -> None:
        self.partition = partition or ''
        if default_expiration is None:
            self.default_expiration = int(Environment.instance().get(self.EXPIRATION_ENV) or self.DEFAULT_EXPIRATION)
        else:
            self.default_expiration = int(default_expiration)

        self.host = host or Environment.instance().get(self.HOST_ENV)
        self.password = password or Environment.instance().get(self.PASSWORD_ENV)

        self._redis: Any
        if self.host:
            import redis
            self._redis = redis.StrictRedis(host=self.host, password=self.password)
        else:
            import fakeredis
            self._redis = fakeredis.FakeStrictRedis()

    def ping(self) -> bool:
        result: bool = self._redis.ping()
        return result

    def get(self, name: str) -> bytes | None:
        result: bytes | None = self._redis.get(self.partition + name)
        return result

    def set(self, name: str, value: str | bytes, **kwargs: Any) -> bool | None:
        if 'ex' not in kwargs and self.default_expiration:
            kwargs['ex'] = self.default_expiration
        result: bool | None = self._redis.set(self.partition + name, value, **kwargs)
        return result

    def lock(self, name: str, **kwargs: Any) -> Any:
        return self._redis.lock(self.partition + name, **kwargs)

    def delete(self, *names: str) -> int:
        names_to_delete = [self.partition + name for name in names]
        result: int = self._redis.delete(*names_to_delete)
        return result

    def scan_iter(self, match: str | None = None, **kwargs: Any) -> Iterator[bytes]:
        for key in self._redis.scan_iter(match=self.partition + (match or '*'), **kwargs):
            yield key[len(self.partition):]
