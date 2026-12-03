#!/usr/bin/env python3

import json
import os
import sys
from urllib.parse import parse_qs

user_agent = os.environ.get('HTTP_USER_AGENT', '')
query = parse_qs(os.environ.get('QUERY_STRING', ''))
frame = query.get('frame', [''])[0]
child = query.get('child', [''])[0] == '1'


def script_string(value):
    return json.dumps(value).replace('</', '<\\/')


child_frame = ''
if child:
    child_frame = (
        '    let iframe = document.createElement("iframe");\n'
        '    iframe.src = "user-agent-echo.py?frame=grandchild";\n'
        '    document.body.appendChild(iframe);\n'
    )

sys.stdout.write(
    'Content-Type: text/html\r\n\r\n'
    '<!DOCTYPE html>\n'
    '<html>\n'
    '<body>\n'
    '<p id="header"></p>\n'
    '<script>\n'
    '    const frame = {frame};\n'
    '    const header = {header};\n'
    '    document.getElementById("header").textContent = header;\n'
    '{child_frame}'
    '    top.postMessage({{ frame, header, navigatorUserAgent: navigator.userAgent }}, "*");\n'
    '</script>\n'
    '</body>\n'
    '</html>\n'.format(frame=script_string(frame), header=script_string(user_agent), child_frame=child_frame)
)
