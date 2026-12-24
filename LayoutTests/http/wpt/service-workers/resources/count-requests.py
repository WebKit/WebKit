def main(request, response):
    token = request.GET.first(b"token")
    headers = [(b"Content-Type", b"text/plain"), (b"Cache-Control", b"no-store")]
    stash = request.server.stash
    with stash.lock:
        count = stash.take(token) or 0
        if request.GET.first(b"action", b"") != b"count":
            count += 1
        stash.put(token, count)
    return headers, str(count)
