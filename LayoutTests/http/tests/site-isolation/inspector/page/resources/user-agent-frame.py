#!/usr/bin/env python3

import json
import os
import sys

user_agent = os.environ.get('HTTP_USER_AGENT', '')

sys.stdout.write(
    'Content-Type: text/html\r\n\r\n'
    '<!DOCTYPE html>\n'
    '<script>window.requestUserAgent = {};</script>\n'
    '<p>Cross-origin frame for user agent override test.</p>\n'.format(json.dumps(user_agent).replace('<', '\\u003c'))
)
