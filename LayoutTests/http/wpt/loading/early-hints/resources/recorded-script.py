def _stash_dir(request):
    return u"/".join(request.url_parts.path.split(u"/")[:-1]) + u"/"


def main(request, response):
    # `id` is a UUID (required for stash keys); it counts how many times this script was fetched.
    ident = request.GET.first(b"id").decode()
    stash_dir = _stash_dir(request)
    count = request.server.stash.take(ident, stash_dir) or 0
    try:
        request.server.stash.put(ident, count + 1, stash_dir)
    except Exception:
        pass

    cache_control = b"max-age=600" if request.GET.get(b"cacheable") else b"no-store"
    headers = [
        (b"content-type", b"text/javascript"),
        (b"cache-control", cache_control),
    ]
    return (200, u"OK"), headers, b"window.scriptExecuted = true;"
