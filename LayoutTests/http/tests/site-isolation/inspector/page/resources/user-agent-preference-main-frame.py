#!/usr/bin/env python3

import json
import os
import sys

user_agent = os.environ.get('HTTP_USER_AGENT', '')

sys.stdout.write(
    'Content-Type: text/html\r\n\r\n'
    '<!DOCTYPE html>\n'
    '<style>\n'
    'body {{ color: blue; }}\n'
    '@media (prefers-color-scheme: dark) {{\n'
    '    body {{ color: green; }}\n'
    '}}\n'
    '</style>\n'
    '<body>\n'
    '<p>Main frame document for the user agent and user preference override test.</p>\n'
    '<script>\n'
    '    window.firstState = {{\n'
    '        requestUserAgent: {},\n'
    '        navigatorUserAgent: navigator.userAgent,\n'
    '        prefersDark: matchMedia("(prefers-color-scheme: dark)").matches,\n'
    '        color: getComputedStyle(document.body).color,\n'
    '    }};\n'
    '</script>\n'
    '</body>\n'.format(json.dumps(user_agent).replace('<', '\\u003c'))
)
