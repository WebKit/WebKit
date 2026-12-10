#!/usr/bin/env python3

import os
import sys
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)
etag = '"revalidated-iframe-etag"'

if os.environ.get('HTTP_IF_NONE_MATCH') == etag:
    sys.stdout.write('status: 304\r\n')
    if 'bad-content-type' in query:
        sys.stdout.write('Content-Type: text/plain\r\n')
    sys.stdout.write('Cache-Control: no-cache\r\n')
    sys.stdout.write(f'ETag: {etag}\r\n')
    sys.stdout.write('\r\n')
    sys.exit(0)

sys.stdout.write('Content-Type: text/html; charset=utf-8\r\n')
sys.stdout.write('Cache-Control: no-cache\r\n')
sys.stdout.write(f'ETag: {etag}\r\n')
sys.stdout.write('\r\n')
sys.stdout.write(
    '<!DOCTYPE html>\n'
    '<html>\n'
    '<head><title>Revalidated child</title></head>\n'
    '<body><p>revalidated-child-marker</p></body>\n'
    '</html>\n'
)
