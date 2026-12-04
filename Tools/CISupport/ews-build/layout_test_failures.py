# Copyright (C) 2019-2025 Apple Inc. All rights reserved.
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

import json
import logging
import re

_log = logging.getLogger(__name__)


class LayoutTestFailures(object):
    _JSON_PREFIX = "ADD_RESULTS("
    _JSON_SUFFIX = ");"

    # run-webkit-tests reports these for all non-pass results.
    FAILURE_REPORTS = ('REGRESSION', 'MISSING')
    FLAKY_REPORTS = ('FLAKY',)

    def __init__(self, results, did_exceed_test_failure_limit):
        self.results = results
        self.did_exceed_test_failure_limit = did_exceed_test_failure_limit
        self.flaky_results = {test: result for test, result in results.items() if result.get('report') in self.FLAKY_REPORTS}
        self.failing_tests = [test for test, result in results.items() if result.get('report') in self.FAILURE_REPORTS]

    @classmethod
    def _strip_json_wrapper(cls, json_content):
        if json_content.startswith(cls._JSON_PREFIX) and json_content.endswith(cls._JSON_SUFFIX):
            json_content = json_content[len(cls._JSON_PREFIX):-len(cls._JSON_SUFFIX)]
            # Results written to a driver's subdirectory are labelled with it, as in ADD_RESULTS('wk1',{...});
            return re.sub(r"^'[^']*',", '', json_content)
        return json_content

    @classmethod
    def results_from_string(cls, string):
        if not string:
            _log.info('Error while parsing layout-test json, empty json')
            return None

        content_string = cls._strip_json_wrapper(string.strip())
        # Workaround for https://github.com/buildbot/buildbot/issues/4906
        content_string = ''.join(content_string.splitlines())
        try:
            json_dict = json.loads(content_string)
        except json.JSONDecodeError as e:
            _log.info('Exception while parsing layout-test json: %s, json data being parsed: %s', e, string)
            return None

        results = {}

        def collect_tests_that_did_not_pass(test, result):
            if result.get('report') in cls.FAILURE_REPORTS + cls.FLAKY_REPORTS:
                results[test] = result

        cls.parse_full_results_json(json_dict['tests'], collect_tests_that_did_not_pass)
        return cls(results, json_dict.get('interrupted', False))

    @classmethod
    def parse_full_results_json(cls, tree, handler, prefix=''):
        for key in tree:
            new_prefix = (prefix + '/' + key) if prefix else key
            if 'actual' not in tree[key]:
                cls.parse_full_results_json(tree[key], handler, new_prefix)
            else:
                handler(new_prefix, tree[key])
