#!/usr/bin/env python3

import os
import sys

query = os.environ.get('QUERY_STRING', '')
max_age = 1000 if 'fresh' in query else 0

# 'no304' answers a conditional request with a full 200 instead of a 304.
if os.environ.get('HTTP_IF_NONE_MATCH', '') and 'no304' not in query:
    sys.stdout.write(
        'status: 304\r\n'
        'ETag: "v1"\r\n\r\n'
    )
    sys.exit(0)

sys.stdout.write(
    'status: 200\r\n'
    'Content-Type: text/css\r\n'
    'ETag: "v1"\r\n'
    f'Cache-Control: max-age={max_age}\r\n\r\n'
    '#a { color: red; }'
)
