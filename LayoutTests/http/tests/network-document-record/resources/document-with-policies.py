#!/usr/bin/env python3

import os
import sys
from urllib.parse import parse_qs

query = parse_qs(os.environ.get('QUERY_STRING', ''), keep_blank_values=True)
headers = {
    'csp': 'Content-Security-Policy',
    'csp-report-only': 'Content-Security-Policy-Report-Only',
    'coep': 'Cross-Origin-Embedder-Policy',
    'coop': 'Cross-Origin-Opener-Policy',
    'coop-report-only': 'Cross-Origin-Opener-Policy-Report-Only',
    'referrer-policy': 'Referrer-Policy',
}

sys.stdout.write('Content-Type: text/html\r\n')
for parameter, header in headers.items():
    if parameter in query:
        sys.stdout.write('{}: {}\r\n'.format(header, query[parameter][0]))
sys.stdout.write('\r\n<!DOCTYPE html><p>Document with policies</p>\r\n')
