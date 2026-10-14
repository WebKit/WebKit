#!/usr/bin/env python3

# Prints the absolute filesystem path of an image that exists in the checkout. A test which
# needs to name a source file in an IPC message cannot derive this path itself, because it is
# loaded over HTTP and so has no filesystem path of its own.

import os
import sys

image = os.path.realpath(os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', '..', '..', 'http', 'tests', 'resources', 'square100.png'))

sys.stdout.write('Content-Type: text/plain\r\n')
sys.stdout.write('Cache-Control: no-store\r\n\r\n')
sys.stdout.write(image if os.path.isfile(image) else '')
