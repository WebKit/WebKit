#!/usr/bin/env python3

import os
import sys
from urllib.parse import parse_qs

# A test page for redirect-chain-for-cross-site-redirect.html.
#   redirectOnSecondLoad=<url>: the second load of the page redirects to <url>.
#   coop: the page has a Cross-Origin-Opener-Policy.

cookie = 'redirect-chain-page-loaded'
query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)
redirect_url = query.get('redirectOnSecondLoad', [None])[0]

sys.stdout.write(
    'Content-Type: text/html\r\n'
    'Cache-Control: no-store\r\n'
)

if redirect_url:
    if cookie in os.environ.get('HTTP_COOKIE', ''):
        sys.stdout.write(
            'status: 302\r\n'
            'Location: {}\r\n'
            'Set-Cookie: {}=; Max-Age=0\r\n\r\n'.format(redirect_url, cookie)
        )
        sys.exit(0)
    sys.stdout.write('Set-Cookie: {}=1\r\n'.format(cookie))

if 'coop' in query:
    sys.stdout.write('Cross-Origin-Opener-Policy: same-origin\r\n')

sys.stdout.write(
    '\r\n'
    '<!DOCTYPE html>\n'
    '<html>\n'
    '<head>\n'
    '<script src="/inspector/resources/inspector-test.js"></script>\n'
    '<script>\n'
    'function test() { }\n'
    '</script>\n'
    '</head>\n'
    '<body onload="runTest()">\n'
    '</body>\n'
    '</html>\n'
)
