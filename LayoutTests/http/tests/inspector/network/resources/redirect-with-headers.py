#!/usr/bin/env python3

import os
import sys
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)
hop = int(query.get('hop', [1])[0])
cacheable = 'cacheable' in query
if cacheable:
    location = '/resources/square100.png'
else:
    location = 'redirect-with-headers.py?hop=2' if hop == 1 else 'redirect.py'
cache_control = 'Cache-Control: max-age=3600\r\n' if cacheable else ''

sys.stdout.write(
    'Status: 302 Found\r\n'
    'Location: {}\r\n'
    'Server-Timing: app;dur={}\r\n'
    'X-Probe: hop-{}\r\n'
    '{}\r\n'.format(location, hop, hop, cache_control)
)
