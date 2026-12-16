#!/usr/bin/env python3

import os
import re
import sys
import tempfile
import time
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)
mode = query.get('mode', [''])[0]
token = query.get('token', [''])[0]

if not re.match(r'^[A-Za-z0-9._-]{1,64}$', token):
    sys.stdout.write('Content-Type: text/plain\r\n\r\ninvalid token')
    sys.exit(0)

prefix = os.path.join(tempfile.gettempdir(), 'WebKit-resource-timing-held-document-' + token)
arrived_flag = prefix + '-arrived'
released_flag = prefix + '-released'


def remove(path):
    try:
        os.unlink(path)
    except OSError:
        pass


if mode == 'arrived':
    sys.stdout.write('Content-Type: text/plain\r\nCache-Control: no-store\r\n\r\n')
    sys.stdout.write('yes' if os.path.exists(arrived_flag) else 'no')
    sys.exit(0)

if mode == 'release':
    open(released_flag, 'w').close()
    sys.stdout.write('Content-Type: text/plain\r\nCache-Control: no-store\r\n\r\nreleased')
    sys.exit(0)

open(arrived_flag, 'w').close()
deadline = time.time() + 30
while not os.path.exists(released_flag) and time.time() < deadline:
    time.sleep(0.05)
remove(arrived_flag)
remove(released_flag)

sys.stdout.write(
    'Content-Type: text/html\r\n'
    'Cache-Control: no-store\r\n\r\n'
    '<!DOCTYPE html>\n'
    '<script>window.addEventListener("load", () => top.postMessage("child-done", "*"));</script>\n'
)
