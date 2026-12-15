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

from urllib.parse import parse_qs

from buildbot.plugins import util
from buildbot.www import oauth2, resource
from twisted.internet import defer


def redirect_from_state(state):
    if isinstance(state, bytes):
        state = state.decode('utf-8', errors='replace')
    redirects = parse_qs(state).get('redirect', [])
    return redirects[0] if redirects else None


class LoginResource(oauth2.OAuth2LoginResource):
    # Works around https://github.com/buildbot/buildbot/issues/9393. Buildbot parses the OAuth state as bytes
    # but then looks up the str key 'redirect'.
    # FIXME: Remove this, redirect_from_state and GitHubAuth once https://github.com/buildbot/buildbot/pull/9394 is in the buildbot version we use.
    @defer.inlineCallbacks
    def renderLogin(self, request):
        try:
            yield super().renderLogin(request)
        except resource.Redirect:
            if request.args.get(b'code', [b''])[0]:
                redirect = redirect_from_state(request.args.get(b'state', [b''])[0])
                if redirect:
                    raise resource.Redirect(self.auth.homeUri + '#' + redirect)
            raise


class GitHubAuth(util.GitHubAuth):
    def getLoginResource(self):
        return LoginResource(self.master, self)
