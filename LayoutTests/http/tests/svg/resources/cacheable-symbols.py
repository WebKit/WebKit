#!/usr/bin/env python3

import sys

max_age = 12 * 31 * 24 * 60 * 60

# A freshly cacheable external SVG document, so that re-requesting it is a synchronous memory cache
# hit (CachedResourceLoader::RevalidationPolicy::Use) rather than a revalidation.
sys.stdout.write(
    f'Cache-Control: public, max-age={max_age}\r\n'
    'Content-Type: image/svg+xml\r\n\r\n'
    '<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100">\n'
    '<symbol id="sym"><rect width="10" height="10" fill="red"/></symbol>\n'
    '<symbol id="sym2"><rect width="10" height="10" fill="orange"/></symbol>\n'
    '</svg>\n'
)
sys.exit(0)
