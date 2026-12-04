#!/usr/bin/env python3

import os
import sys
import tempfile
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)
token = query.get('token', [''])[0]
if not token.isdigit():
    sys.stdout.write('status: 400\r\n\r\n')
    sys.exit(0)

state_file = os.path.join(tempfile.gettempdir(), 'speculative-credentialless-frame-' + token)
first_load = not os.path.exists(state_file)
open(state_file, 'w').close()

sys.stdout.write(
    'Content-Type: text/html\r\n'
    'Cache-Control: max-age=0\r\n'
    'Cross-Origin-Embedder-Policy: credentialless\r\n'
    '\r\n'
)

if first_load:
    sys.stdout.write('<script src="http://127.0.0.1:8080/cache/disk-cache/speculative-validation/resources/credentialless-subresource.py?token={}"></script>\n'.format(token))
