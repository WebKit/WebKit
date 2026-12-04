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

state_file = os.path.join(tempfile.gettempdir(), 'speculative-credentialless-subresource-' + token)

if 'query' in query:
    revalidations = []
    if os.path.exists(state_file):
        with open(state_file) as file:
            revalidations = file.read().split()
    sys.stdout.write(
        'Content-Type: application/json\r\n'
        'Cache-Control: no-store\r\n'
        'Access-Control-Allow-Origin: *\r\n'
        '\r\n'
        + json.dumps({'count': len(revalidations), 'withCookies': revalidations.count('cookie')})
    )
    sys.exit(0)

if os.environ.get('HTTP_IF_NONE_MATCH'):
    with open(state_file, 'a') as file:
        file.write('cookie\n' if os.environ.get('HTTP_COOKIE') else 'none\n')
    sys.stdout.write(
        'status: 304\r\n'
        'ETag: "credentialless"\r\n'
        '\r\n'
    )
    sys.exit(0)

sys.stdout.write(
    'Content-Type: text/javascript\r\n'
    'Cache-Control: max-age=0\r\n'
    'ETag: "credentialless"\r\n'
    '\r\n'
)
