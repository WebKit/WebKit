# Copyright (C) 2026 Samuel Weinig <sam@webkit.org>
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

import unittest
from unittest import mock

from buildbot.www import resource
from twisted.internet import defer

from . import www_auth


def request(is_secure=True, **args):
    result = mock.Mock()
    result.args = {key.encode(): [value] for key, value in args.items()}
    result.isSecure.return_value = is_secure
    result.sitepath = []
    return result


class TestRedirectFromState(unittest.TestCase):
    def test_bytes(self):
        self.assertEqual(www_auth.redirect_from_state(b'redirect=%2Fbuilders%2F327%2Fbuilds%2F14124'), '/builders/327/builds/14124')

    def test_str(self):
        self.assertEqual(www_auth.redirect_from_state('redirect=%2Fbuilders%2F327'), '/builders/327')

    def test_query(self):
        self.assertEqual(www_auth.redirect_from_state(b'redirect=%2Fbuilders%3Ftags%3D%252BmacOS'), '/builders?tags=%2BmacOS')

    def test_missing(self):
        self.assertIsNone(www_auth.redirect_from_state(b''))
        self.assertIsNone(www_auth.redirect_from_state(b'other=1'))


class TestLoginResource(unittest.TestCase):
    HOME = 'https://ews-build.webkit.org/'

    def render(self, upstream_url, **args):
        login = www_auth.LoginResource.__new__(www_auth.LoginResource)
        login.auth = mock.Mock(homeUri=self.HOME)

        def renderLogin(self, request):
            raise resource.Redirect(upstream_url)

        with mock.patch('buildbot.www.oauth2.OAuth2LoginResource.renderLogin', renderLogin):
            failure = self.failureResultOf(login.renderLogin(request(**args)), resource.Redirect)
        return failure.value.url

    def failureResultOf(self, deferred, expected):
        failures = []
        deferred.addErrback(failures.append)
        self.assertEqual(len(failures), 1)
        self.assertIsInstance(failures[0].value, expected)
        return failures[0]

    def test_returns_to_original_page(self):
        url = self.render(self.HOME, code=b'abc', state=b'redirect=%2Fbuilders%2F327%2Fbuilds%2F14124')
        self.assertEqual(url, resource.Redirect(self.HOME + '#/builders/327/builds/14124').url)

    def test_no_state(self):
        self.assertEqual(self.render(self.HOME, code=b'abc'), resource.Redirect(self.HOME).url)

    def test_redirect_to_github_is_untouched(self):
        github = 'https://github.com/login/oauth/authorize?client_id=1'
        self.assertEqual(self.render(github, state=b'redirect=%2Fbuilders'), resource.Redirect(github).url)
        self.assertEqual(self.render(github, redirect=b'/builders'), resource.Redirect(github).url)
