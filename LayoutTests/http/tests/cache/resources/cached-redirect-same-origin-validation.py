#!/usr/bin/env python3

import json
import os
import sys
import tempfile
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)
token = query.get('token', [''])[0]
if not token.isdigit():
    sys.stdout.write('status: 400\r\n\r\n')
    sys.exit(0)


def marker(name):
    return os.path.join(tempfile.gettempdir(), 'cached-redirect-same-origin-validation-{}-{}'.format(name, token))


if 'report' in query:
    sys.stdout.write(
        'Content-Type: application/json\r\n'
        'Cache-Control: no-store\r\n'
        '\r\n'
        + json.dumps({name: os.path.isfile(marker(name)) for name in ('source', 'target')})
    )
    sys.exit(0)

name = 'target' if 'target' in query else 'source'
etag = '"{}"'.format(token)
if os.environ.get('HTTP_IF_NONE_MATCH'):
    open(marker(name), 'w').close()
    if os.environ.get('HTTP_IF_NONE_MATCH') == etag:
        sys.stdout.write('status: 304\r\nETag: {}\r\nCache-Control: no-cache\r\n\r\n'.format(etag))
        sys.exit(0)

if name == 'source':
    sys.stdout.write(
        'status: 302\r\n'
        'Location: cached-redirect-same-origin-validation.py?target&token={}\r\n'
        'Cache-Control: max-age=3600\r\n'
        '\r\n'.format(token)
    )
    sys.exit(0)

sys.stdout.write(
    'Content-Type: text/plain\r\n'
    'ETag: {}\r\n'
    'Cache-Control: no-cache\r\n'
    '\r\n'
    'target'.format(etag)
)
