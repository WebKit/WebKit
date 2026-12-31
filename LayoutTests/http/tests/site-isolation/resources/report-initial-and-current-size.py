#!/usr/bin/env python3

# Reports the frame's size when its inline script first ran, its current size, and how many resize events it has seen.
# Query parameters:
#   hold=<token>                hold the response until mode=release is requested for <token>
#   mode=arrived&token=<token>  reply "yes" if a request held with <token> has arrived, else "no"
#   mode=release&token=<token>  release the request held with <token>
#   redirect=<url>              respond with a 302 to <url> instead (after the hold)
#   css=1                       respond with text/css instead of an HTML document
#   slowSubresourceToken=<tok>  keep the document loading with a held image using token <tok>
#   notifyReady=<id>            post { ready: <id>, initialInnerWidth, initialInnerHeight } after layout

import os
import re
import sys
import tempfile
import time
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''))


def validate_token(token):
    if not re.match(r'^[A-Za-z0-9._-]{1,64}$', token):
        sys.stdout.write('Status: 400 Bad Request\r\nContent-Type: text/plain\r\n\r\ninvalid token')
        sys.exit(0)


def flag_paths(token):
    validate_token(token)
    prefix = os.path.join(tempfile.gettempdir(), 'WebKit-site-isolation-held-response-' + token)
    return prefix + '-arrived', prefix + '-released'


def remove(path):
    try:
        os.unlink(path)
    except OSError:
        pass


mode = query.get('mode', [None])[0]
if mode in ('arrived', 'release'):
    arrived_flag, released_flag = flag_paths(query.get('token', [''])[0])
    if mode == 'release':
        if os.path.exists(arrived_flag):
            open(released_flag, 'w').close()
        reply = 'released'
    else:
        reply = 'yes' if os.path.exists(arrived_flag) else 'no'
    sys.stdout.write('Content-Type: text/plain\r\nCache-Control: no-store\r\n\r\n' + reply)
    sys.exit(0)

hold = query.get('hold', [None])[0]
if hold:
    arrived_flag, released_flag = flag_paths(hold)
    open(arrived_flag, 'w').close()
    deadline = time.time() + 120
    released = False
    while time.time() < deadline:
        if os.path.exists(released_flag):
            released = True
            break
        time.sleep(0.01)
    remove(arrived_flag)
    remove(released_flag)
    if not released:
        sys.stdout.write('Status: 504 Gateway Timeout\r\nContent-Type: text/plain\r\n\r\nhold timed out')
        sys.stdout.flush()
        sys.exit(0)

if query.get('css', ['0'])[0] == '1':
    sys.stdout.write(
        'Content-Type: text/css\r\n'
        'Cache-Control: no-store\r\n'
        '\r\n'
        'body { margin: 0; }\n'
    )
    sys.stdout.flush()
    sys.exit(0)

redirect = query.get('redirect', [None])[0]
if redirect:
    redirect = redirect.replace('\r', '').replace('\n', '')
    sys.stdout.write(
        'Status: 302 Found\r\n'
        f'Location: {redirect}\r\n'
        'Cache-Control: no-store\r\n'
        '\r\n'
    )
    sys.stdout.flush()
    sys.exit(0)

slow_subresource_token = query.get('slowSubresourceToken', [None])[0]
if slow_subresource_token:
    validate_token(slow_subresource_token)
notify_ready = query.get('notifyReady', [None])[0]
if notify_ready:
    validate_token(notify_ready)

sys.stdout.write(
    'Content-Type: text/html\r\n'
    'Cache-Control: no-store\r\n'
    '\r\n'
    '<script>\n'
    'const initialInnerWidth = innerWidth;\n'
    'const initialInnerHeight = innerHeight;\n'
    'let resizeCount = 0;\n'
    'addEventListener("resize", () => ++resizeCount);\n'
)
if slow_subresource_token:
    sys.stdout.write(
        'const img = document.createElement("img");\n'
        f'img.src = "/site-isolation/resources/report-initial-and-current-size.py?css=1&hold={slow_subresource_token}";\n'
        'document.documentElement.appendChild(img);\n'
    )
sys.stdout.write(
    'addEventListener("message", event => {\n'
    '    if (event.data !== "report")\n'
    '        return;\n'
    '    event.source.postMessage({\n'
    '        initialInnerWidth,\n'
    '        initialInnerHeight,\n'
    '        innerWidth,\n'
    '        innerHeight,\n'
    '        resizeCount,\n'
    '    }, "*");\n'
    '});\n'
)
if notify_ready:
    sys.stdout.write(
        'document.documentElement.offsetHeight;\n'
        f'parent.postMessage({{ ready: "{notify_ready}", initialInnerWidth, initialInnerHeight }}, "*");\n'
    )
sys.stdout.write('</script>\n')
sys.stdout.flush()
