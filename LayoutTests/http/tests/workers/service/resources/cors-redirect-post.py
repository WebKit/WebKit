#!/usr/bin/env python3

import os
import sys

method = os.environ.get('REQUEST_METHOD', 'GET')
query = os.environ.get('QUERY_STRING', '')
origin = os.environ.get('HTTP_ORIGIN', '*')

if 'target' in query:
    content_type = os.environ.get('CONTENT_TYPE', '')
    sys.stdout.write(
        'Access-Control-Allow-Origin: {}\r\n'
        'Cache-Control: no-store\r\n'
        'Content-Type: text/plain\r\n\r\n'.format(origin)
    )
    sys.stdout.write('content-type={};method={}'.format(content_type, method))
    sys.exit(0)

target = 'http://localhost:8080/workers/service/resources/cors-redirect-post.py?target'

sys.stdout.write(
    'Status: 307 Temporary Redirect\r\n'
    'Location: {}\r\n'
    'Access-Control-Allow-Origin: {}\r\n'
    'Cache-Control: no-store\r\n'
    'Content-Type: text/plain\r\n\r\n'.format(target, origin)
)
