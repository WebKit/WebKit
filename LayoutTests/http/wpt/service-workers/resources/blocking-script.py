import time


def update_request_count(request, increment=0):
    key = request.GET[b"token"]
    with request.server.stash.lock:
        count = (request.server.stash.take(key) or 0) + increment
        request.server.stash.put(key, count)
    return count


def main(request, response):
    response.headers.set(b"Cache-Control", b"no-store")

    if request.GET.first(b"action", None) == b"count":
        response.headers.set(b"Content-Type", b"text/plain")
        return str(update_request_count(request))

    index = update_request_count(request, increment=1)
    if index <= int(request.GET.first(b"block")):
        deadline = time.monotonic() + 30
        while update_request_count(request) == index and time.monotonic() < deadline:
            time.sleep(0.05)

    response.headers.set(b"Content-Type", b"text/javascript")
    return ""
