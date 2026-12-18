#!/usr/bin/env python3

import sys
import time


def write_chunk(data):
    sys.stdout.buffer.write(f"{len(data):x}\r\n".encode("ascii"))
    sys.stdout.buffer.write(data)
    sys.stdout.buffer.write(b"\r\n")
    sys.stdout.buffer.flush()


sys.stdout.buffer.write(
    b"HTTP/1.1 200 OK\r\n"
    b"Content-Type: text/plain\r\n"
    b"Cache-Control: max-age=60\r\n"
    b"Access-Control-Allow-Origin: *\r\n"
    b"Transfer-Encoding: chunked\r\n"
    b"Connection: close\r\n\r\n"
)
sys.stdout.buffer.flush()

time.sleep(0.1)
write_chunk(b"first-" + (b"a" * 32768))
time.sleep(0.1)
write_chunk(b"-second-" + (b"b" * 32768))
time.sleep(0.1)
write_chunk(b"-third")
sys.stdout.buffer.write(b"0\r\n\r\n")
sys.stdout.buffer.flush()
