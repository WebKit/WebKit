#!/usr/bin/env python3

import os
import sys
import time

from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)

try:
    stall = min(float(query.get('stall', ['0'])[0]), 10)
except ValueError:
    stall = 0

previous_process_identifier = query.get('pid', ['0'])[0]
if not previous_process_identifier.isdigit():
    previous_process_identifier = '0'

expected_user_agent = query.get('expectedUserAgent', [''])[0]

# Stall before sending anything, so that the navigation stays provisional in the UI process
# while the test changes page settings.
time.sleep(stall)

sys.stdout.write(
    'Cache-Control: no-store\r\n'
    'Content-Type: text/html\r\n\r\n'
    '<!DOCTYPE html>\n'
    '<style>body {{ height: 2000px; margin: 0; }}</style>\n'
    '<audio id="audio"></audio>\n'
    '<script>\n'
    'if (window.testRunner)\n'
    '    testRunner.dumpAsText();\n'
    'const previousProcessIdentifier = {};\n'
    'const expectedUserAgent = "{}";\n'
    'const results = [];\n'
    'results.push(internals.processIdentifier != previousProcessIdentifier ? "PASS: the cross-site navigation swapped process." : "FAIL: the cross-site navigation did not swap process.");\n'
    'results.push(navigator.userAgent == expectedUserAgent ? "PASS: the committed page has the custom user agent." : "FAIL: the committed page does not have the custom user agent.");\n'
    'results.push(internals.isEffectivelyMuted(document.getElementById("audio")) ? "PASS: the committed page is muted." : "FAIL: the committed page is not muted.");\n'
    'results.push(innerWidth == document.documentElement.clientWidth ? "PASS: the committed page has overlay scroll bars." : "FAIL: the committed page has classic scroll bars.");\n'
    'document.write(results.join("<br>"));\n'
    'if (window.testRunner)\n'
    '    testRunner.notifyDone();\n'
    '</script>\n'.format(previous_process_identifier, expected_user_agent)
)
