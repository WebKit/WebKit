import fcntl
import json
import os.path
import re
import time

from wptserve.utils import isomorphic_decode

"""Serves a media file the way the HbbTV HTML52090 test server does.

Every response to /media, even one for a request without a Range header, is
"206 Partial Content" with "Content-Range: bytes first-last/total" and no
Content-Length. The body is sent with chunked transfer encoding in 10 pieces,
1 second apart, so the whole download takes about 10 seconds.

Supported parameters:

?action=media&id=123 Serves media for the given test id (for reporting later).
?action=media&id=123&cl=1 Adds Content-Length (control case).
?action=report&id=123 Returns every media request seen so far for the given test id, with its Range header.
?action=clear&id=123 Clears the temporary file for a given test id.
?action=sanitycheck Used to check that this script is properly serving at the expected port.
"""

# Constants to force the file to be served slowly, so it's detected as a Live stream
# in case the fix to compute length from the content range is not present in WebKit.
# Without this, the browser downloads the whole media quickly and can know the length
# from the amount of data downloaded, defeating the purpose of this test.
PIECES = 10
PAUSE = 0.5

# If you're a developer from the future needing to debug this test, this is a gift for you.
DEBUG = False

media_file = os.path.join(os.path.dirname(isomorphic_decode(__file__)), u"long-audio.mp4")
report_filename_template = "/tmp/layout-test-206-partial-content-no-content-length-report-%d.txt"

if DEBUG:
    logfile = open("/tmp/layout-test-206-partial-content-no-content-length-debug.txt", "a")


def log(msg):
    if (DEBUG):
        print(time.strftime("%H:%M:%S ") + msg, flush=True, file=logfile)


def test_id(request):
    try:
        return int(request.GET.first(b"id", b"0").decode("utf-8"))
    except ValueError:
        return 0


def store_result(id, msg):
    with open(report_filename_template % (id), "a") as report_file:
        fcntl.flock(report_file.fileno(), fcntl.LOCK_EX)
        print(msg, flush=True, file=report_file)
        fcntl.flock(report_file.fileno(), fcntl.LOCK_UN)
        report_file.close()


def get_report(id):
    try:
        report = []
        with open(report_filename_template % (id), "r") as report_file:
            fcntl.flock(report_file.fileno(), fcntl.LOCK_EX)
            for line in report_file.read().splitlines():
                report.append(json.loads(line))
            fcntl.flock(report_file.fileno(), fcntl.LOCK_UN)
            report_file.close()
    except OSError:
        report = [{"error": "Error reading file: %s" % (report_filename_template % (id))}]
    return report


def clear_report(id):
    os.remove(report_filename_template % (id))


def send_body(response, code, body, ctype):
    if isinstance(body, str):
        body = body.encode()
    response.writer.write_status(code)
    response.writer.write_header(b"Content-Type", ctype)
    response.writer.write_header(b"Content-Length", str(len(body)))
    response.writer.write_header(b"Cache-Control", b"no-cache, no-store")
    response.writer.write_header(b"Access-Control-Allow-Origin", b"*")
    response.writer.end_headers()
    response.writer.write(body)


def media(request, response):
    total = os.path.getsize(media_file)
    id = test_id(request)

    response.add_required_headers = False

    range_header = request.headers.get(b'Range', b'')
    range_header_match = range_header and re.search(r'^bytes=(\d*)-(\d*)$', range_header.decode("utf-8"))
    if range_header_match:
        start, end = range_header_match.groups()
        start = int(start) if start else 0
        end = int(end) if end else total - 1
        end = min(end, total - 1)
    else:
        start, end = 0, total - 1
    length = end - start + 1

    with_cl = request.GET.first(b"cl", b"") == b"1"

    store_result(id, json.dumps({"range": range_header.decode("utf-8"), "start": start, "total": total}))
    log("Id %d: GET media Range=%s -> 206 bytes %d-%d/%d, %s" % (
        id, range_header.decode("utf-8"), start, end, total, "Content-Length" if with_cl else "chunked, no Content-Length"))

    response.writer.write_status(206)
    response.writer.write_header(b"Content-Type", b"audio/mp4")
    response.writer.write_header(b"Accept-Ranges", b"bytes")
    response.writer.write_header(b"Content-Range", b"bytes %d-%d/%d" % (start, end, total))
    response.writer.write_header(b"Cache-Control", b"no-cache, no-store, must-revalidate")
    response.writer.write_header(b"Access-Control-Allow-Origin", b"*")

    if with_cl:
        response.writer.write_header(b"Content-Length", str(length))
    else:
        response.writer.write_header(b"Transfer-Encoding", b"chunked")

    response.writer.end_headers()

    piece = length // PIECES
    with open(media_file, "rb") as f:
        f.seek(start)
        k = start
        for i in range(PIECES):
            data_wanted_length = piece if i < PIECES - 1 else length - piece * (PIECES - 1)
            if (data_wanted_length == 0):
                continue
            data = f.read(data_wanted_length)
            data_length = len(data)
            log("Id %d: Sending block: i=%d of [%d, %d], PIECES=%d, with_cl=%s, want to read [%d, %d] bytes, actually read [%d, %d]" % (
                id, i, start, end, PIECES, with_cl, k, k + data_wanted_length - 1, k, k + data_length - 1))
            response.writer.write((b"%x\r\n" % data_length + data + b"\r\n") if not with_cl else data)
            h = data.hex()
            log("Id %d: Sent %d bytes" % (id, data_length))
            k = k + data_length
            if i < PIECES - 1:
                time.sleep(PAUSE)
    if not with_cl:
        response.writer.write(b"0\r\n\r\n")
    log("Id %d: File serving completed" % (id))


def main(request, response):
    action = request.GET.first(b"action", b"")
    id = test_id(request)
    if action == b"media":
        media(request, response)
    if action == b"report":
        send_body(response, 200, json.dumps(get_report(id)), "application/json")
    if action == b"clear":
        send_body(response, 200, json.dumps(clear_report(id)), "application/json")
    if action == b"sanitycheck":
        send_body(response, 200, "Test ready", "text/plain")
