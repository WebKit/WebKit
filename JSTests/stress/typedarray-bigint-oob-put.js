function assertThrowsTypeError(fn) {
    try {
        fn();
    } catch (e) {
        if (e instanceof TypeError)
            return;
        throw e;
    }
    throw new Error("expected TypeError");
}

function put(ta, i) {
    ta[i] = 1;
}
noInline(put);

let uint32 = new Uint32Array(2);
let int32 = new Int32Array(2);
for (let k = 0; k < 200000; ++k) {
    put(uint32, 0);
    put(int32, 0);
}
for (let k = 0; k < 200000; ++k) {
    put(uint32, 2);
    put(int32, 2);
}

if (uint32[0] !== 1)
    throw new Error("in-bounds integer store");
put(uint32, 2);

assertThrowsTypeError(() => put(new BigInt64Array(2), 2));
assertThrowsTypeError(() => put(new BigUint64Array(2), 2));
assertThrowsTypeError(() => put(new BigInt64Array(2), 0));
assertThrowsTypeError(() => put(new BigUint64Array(2), 0));

let big = new BigInt64Array(2);
big[1] = 1n;
assertThrowsTypeError(() => put(big, 5));
if (big[1] !== 1n)
    throw new Error("bigint array was stored as a number");
