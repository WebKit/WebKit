#!/usr/bin/env python3

import html
import os
import sys
import time
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''))
delay = min(float(query.get('delay', ['0.2'])[0]), 2.0)
status = query.get('status', ['200'])[0]
xfo = query.get('xfo', [''])[0]
marker = query.get('marker', ['loaded'])[0]

if delay > 0:
    time.sleep(delay)

if status == '204':
    sys.stdout.write(
        'Status: 204 No Content\r\n'
        'Cache-Control: no-store\r\n\r\n'
    )
else:
    headers = [
        'Cache-Control: no-store',
        'Content-Type: text/html; charset=utf-8',
    ]
    if xfo in ('DENY', 'SAMEORIGIN'):
        headers.append(f'X-Frame-Options: {xfo}')
    sys.stdout.write('\r\n'.join(headers) + '\r\n\r\n')
    sys.stdout.write(f'<!doctype html><p id="loaded">{html.escape(marker)}</p>\n')
