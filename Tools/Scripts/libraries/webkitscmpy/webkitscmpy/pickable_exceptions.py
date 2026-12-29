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

import re
from typing import IO, TYPE_CHECKING, Any, Iterable

if TYPE_CHECKING:
    from webkitscmpy import Commit


class PickableExceptions(object):
    '''
    Exceptions to the normal 'pickable' algorithm, usually stored in metadata/commit-data.yaml.
    Each commit declares exactly one of 'excluded' or 'dupe', and may provide an optional 'reason':

        1234@main:
          dupe: 567.8@safari-xxx-branch   # Commit(s) which implement this one without being a recognized cherry-pick
          reason: Re-implemented by hand because of conflicts
        1240@main:
          excluded: Only relevant to main # Never pickable, value is the reason ('true' if no reason is given)

    Commits may be referenced by identifier, hash (at least 7 characters) or revision.
    '''

    FILENAME = 'commit-data.yaml'
    HASH_RE = re.compile(r'^[a-f0-9]{7,40}$')
    REVISION_RE = re.compile(r'^r?(\d+)$')

    class Entry(object):
        def __init__(
            self, commit: str, excluded: bool = False, dupes: Iterable[str] | None = None, reason: str | None = None,
        ) -> None:
            if not commit or not isinstance(commit, str):
                raise ValueError('Pickable exception must specify a commit reference')
            self.commit = commit
            self.excluded = bool(excluded)
            self.dupes = [str(ref) for ref in dupes or []]
            self.reason = reason or None

            if self.excluded and self.dupes:
                raise ValueError("'{}' cannot be both 'excluded' and a 'dupe'".format(self.commit))
            if not self.excluded and not self.dupes:
                raise ValueError("'{}' must declare either 'excluded' or 'dupe'".format(self.commit))

        def to_dict(self) -> dict[str, Any]:
            result: dict[str, Any] = dict()
            if self.excluded:
                # Prefer the compact 'excluded: <reason>' form
                result['excluded'] = self.reason or True
                return result
            result['dupe'] = self.dupes[0] if len(self.dupes) == 1 else list(self.dupes)
            if self.reason:
                result['reason'] = self.reason
            return result

        def __repr__(self) -> str:
            return self.commit

    @classmethod
    def references(cls, commit: Commit) -> set[str]:
        from webkitscmpy import Commit

        result = set()
        if commit.identifier is not None and commit.branch:
            result.add(str(commit))
        if commit.hash:
            result.add(commit.hash[:Commit.HASH_LABEL_SIZE])
        if commit.revision:
            result.add('r{}'.format(commit.revision))
        return result

    @classmethod
    def normalize(cls, reference: str) -> str:
        from webkitscmpy import Commit

        reference = str(reference).strip()
        if cls.HASH_RE.match(reference) and len(reference) >= Commit.HASH_LABEL_SIZE:
            return reference[:Commit.HASH_LABEL_SIZE]
        match = cls.REVISION_RE.match(reference)
        if match and not cls.HASH_RE.match(reference):
            return 'r{}'.format(match.group(1))
        return reference

    @classmethod
    def matches(cls, reference: str, refs: Iterable[str]) -> bool:
        reference = cls.normalize(reference)
        for ref in refs:
            if ref == reference:
                return True
            # Short hashes are matched by prefix
            if cls.HASH_RE.match(reference) and cls.HASH_RE.match(ref) and ref.startswith(reference):
                return True
        return False

    @classmethod
    def _parse_entry(cls, commit: str, data: Any) -> PickableExceptions.Entry:
        if not isinstance(data, dict):
            raise TypeError("'{}' must be a dictionary declaring either 'excluded' or 'dupe'".format(commit))
        unknown = set(data.keys()) - {'excluded', 'dupe', 'reason'}
        if unknown:
            raise ValueError("Unknown keys for '{}': {}".format(commit, ', '.join(sorted(str(key) for key in unknown))))

        reason = data.get('reason')
        excluded = data.get('excluded')
        # 'excluded' may either be a boolean or the reason the commit is excluded
        if isinstance(excluded, str):
            reason = '{}\n{}'.format(excluded, reason) if reason else excluded
            excluded = True
        elif excluded is not None and not isinstance(excluded, bool):
            raise TypeError("'excluded' for '{}' must be a reason or a boolean".format(commit))

        dupes = data.get('dupe')
        if isinstance(dupes, (str, int)):
            dupes = [dupes]
        elif dupes is not None and not isinstance(dupes, list):
            raise TypeError("'dupe' for '{}' must be a commit or list of commits".format(commit))

        return cls.Entry(commit=commit, excluded=bool(excluded), dupes=dupes, reason=reason)

    @classmethod
    def from_dict(cls, data: dict[Any, Any] | None) -> PickableExceptions:
        data = data or {}
        if not isinstance(data, dict):
            raise TypeError('Pickable exceptions must be a dictionary keyed by commit')
        return cls([cls._parse_entry(str(commit), value) for commit, value in data.items()])

    @classmethod
    def load(cls, file: IO[str] | str) -> PickableExceptions:
        import yaml

        try:
            data = yaml.safe_load(file)
        except yaml.YAMLError as error:
            raise ValueError('Failed to parse pickable exceptions: {}'.format(error))
        return cls.from_dict(data)

    @classmethod
    def combine(cls, *exceptions: PickableExceptions | None) -> PickableExceptions:
        '''Combine exceptions from multiple sources (usually the branches on either side of a pick)'''
        result = cls()
        for each in exceptions:
            if each:
                result.entries += each.entries
        return result

    def __init__(self, entries: list[PickableExceptions.Entry] | None = None) -> None:
        self.entries = entries or []

    def to_dict(self) -> dict[str, Any]:
        return {entry.commit: entry.to_dict() for entry in self.entries}

    def save(self, file: IO[str]) -> None:
        import yaml

        yaml.safe_dump(self.to_dict(), file, default_flow_style=False, sort_keys=False)

    def find(self, commit: Commit) -> list[PickableExceptions.Entry]:
        refs = self.references(commit)
        return [entry for entry in self.entries if self.matches(entry.commit, refs)]

    def is_excluded(self, commit: Commit) -> PickableExceptions.Entry | None:
        for entry in self.find(commit):
            if entry.excluded:
                return entry
        return None

    def dupes(self, commit: Commit) -> list[str]:
        result: list[str] = []
        for entry in self.find(commit):
            result += entry.dupes
        return result

    def is_implemented(self, commit: Commit, refs: Iterable[str]) -> bool:
        '''Returns True if the commit has a dupe in the provided set of references (usually the target branch)'''
        refs = list(refs)
        return any(self.matches(dupe, refs) for dupe in self.dupes(commit))

    def __bool__(self) -> bool:
        return bool(self.entries)
