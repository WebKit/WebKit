#!/usr/bin/env python3

import os
import sys

sys.stdout.write(
    'Content-Type: text/plain\r\n'
    'Access-Control-Allow-Origin: *\r\n'
    'Cache-Control: no-cache\r\n\r\n'
    '{}'.format(os.environ.get('HTTP_USER_AGENT', ''))
)
