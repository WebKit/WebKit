#!/usr/bin/env python3

import os
import sys

sys.stdout.write(
    'Content-Type: text/plain\r\n'
    'Cache-Control: no-store\r\n'
    'Vary: Accept\r\n\r\n'
)
sys.stdout.write(os.environ.get('HTTP_ACCEPT', ''))
