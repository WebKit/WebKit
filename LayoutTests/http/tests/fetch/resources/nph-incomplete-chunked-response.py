#!/usr/bin/env python3
import sys

# The nph- prefix makes Apache send this output as is. Otherwise Apache would apply
# its own chunked encoding, including a valid final chunk.
sys.stdout.buffer.write(
    b'HTTP/1.1 200 OK\r\n'
    b'Content-Type: text/plain\r\n'
    b'Transfer-Encoding: chunked\r\n'
    b'Connection: close\r\n'
    b'\r\n'
    b'5\r\nstart\r\n'
)
sys.stdout.flush()
