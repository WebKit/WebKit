def main(request, response):
    referrer = request.headers.get(b"Referer", b"")
    return 200, [(b"Content-Type", b"text/javascript"), (b"Cache-Control", b"no-store")], b"export const referrer = '" + referrer + b"';\n"
