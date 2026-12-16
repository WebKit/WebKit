#!/usr/bin/env python3

import os
import sys

cookieName = 'bfcache_evicted_redirect'
alreadyLoaded = '{}=1'.format(cookieName) in os.environ.get('HTTP_COOKIE', '')

if alreadyLoaded:
    sys.stdout.write(
        'Status: 302 Found\r\n'
        'Location: /navigation/resources/back-forward-cache-evicted-during-policy-check-redirect-target.html\r\n'
        'Set-Cookie: {}=0; path=/; max-age=0\r\n'
        'Cache-Control: no-store\r\n'
        'Content-Type: text/html\r\n\r\n'.format(cookieName)
    )
    sys.exit(0)

sys.stdout.write(
    'Set-Cookie: {}=1; path=/\r\n'
    'Cache-Control: no-store\r\n'
    'Content-Type: text/html\r\n\r\n'
    '<!DOCTYPE html>\n'
    '<p>Page A</p>\n'
    '<script>\n'
    'onpageshow = (event) => {{\n'
    '    if (event.persisted && window.testRunner) {{\n'
    '        console.log("FAIL: Page A was restored from the back/forward cache.");\n'
    '        testRunner.notifyDone();\n'
    '    }}\n'
    '}};\n'
    'onload = () => {{\n'
    '    setTimeout(() => {{\n'
    '        location.href = "back-forward-cache-evicted-during-policy-check-redirect-evict.html";\n'
    '    }}, 0);\n'
    '}};\n'
    '</script>\n'.format(cookieName)
)
