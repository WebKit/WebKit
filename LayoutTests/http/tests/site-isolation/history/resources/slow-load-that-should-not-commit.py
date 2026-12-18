#!/usr/bin/env python3

import sys
import time

sys.stdout.write(
    'Content-Type: text/html\r\n'
    'Cache-Control: no-store\r\n'
    '\r\n'
)
sys.stdout.flush()

time.sleep(1)

sys.stdout.write('<p>This load should never commit.</p>')
sys.stdout.flush()
