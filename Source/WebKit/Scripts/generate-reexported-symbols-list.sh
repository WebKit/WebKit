#!/bin/sh

# Writes WebKit's -reexported_symbols_list: the WebKitShared symbols that WebKit's clients link through WebKit. Those
# are every WK-prefixed C function, constant and Objective-C class, plus the C++ symbols in EXTRA_SYMBOLS_LIST that this
# platform's WebKitShared exports, minus its lines that start with "-".
#
# Usage: generate-reexported-symbols-list.sh WEBKITSHARED_BINARY EXTRA_SYMBOLS_LIST OUTPUT

set -e -o pipefail

binary="$1"
extra="$2"
output="$3"

exports=$(xcrun nm -gUj "${binary}")
wk_symbols=$(printf '%s\n' "${exports}" | grep -E '^(_WK|__WK|_kWK|_OBJC_(CLASS|METACLASS|EHTYPE)_\$__?WK)' || true)
if [ -z "${wk_symbols}" ]; then
    echo "error: ${binary} exports no WK-prefixed symbol, so WebKit would re-export none of its API." >&2
    exit 1
fi

{
    printf '%s\n' "${exports}" | sed 's/^/=/'
    printf '%s\n' "${wk_symbols}"
    grep -v -e '^#' -e '^[[:space:]]*$' "${extra}"
} | awk '/^=/ { exported[substr($0, 2)] = 1; next } /^-/ { excluded[substr($0, 2)] = 1; next } { symbols[$0] = 1 } END { for (symbol in symbols) if ((symbol in exported) && !(symbol in excluded)) print symbol }' | sort > "${output}"
