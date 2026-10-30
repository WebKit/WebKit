//@ skip if $secAccel4Removed
//@ runDefault()

// The Contiguous arm of fastArrayJoin re-validates the receiver's layout before it resumes reading
// through its cached butterfly pointer after a side-effecting toString. A StructureID is only the
// low 32 bits of a Structure cell's address and the arm keeps no reference to that Structure, so a
// StructureID witness can be defeated by ABA: orphan the receiver's Structure inside the callback,
// let the collector sweep its cell, and have the Contiguous -> ArrayStorage conversion allocate its
// new Structure into that same cell. The arm then resumes and reads the ArrayStorage header through
// the stale Contiguous `data` pointer as if it were a JSValue.
//
//   1. setPrototypeOf(a, p1)  gives `a` a Structure (S_i) in the lowest free structure cell.
//   2. setPrototypeOf(a, p2)  (in the callback) pins a successor, which orphans S_i.
//   3. gc()                   sweeps S_i's cell, which is now the lowest free structure cell.
//   4. a.length = N + 1       frees `a`'s butterfly via reallocArrayRightIfPossible.
//   5. a.length = L           shrinks into the pre-cut `e` hole so `a`'s old block stays free.
//   6. a.length = 2 ** 31     converts Contiguous -> ArrayStorage: the new butterfly lands in `a`'s
//                             freed block and the new Structure lands in S_i's freed cell.
//   7. a.length = N           restores publicLength in place.

var L = 65536;
var N = 131072;       // > 8KB so the Contiguous butterfly is a PreciseAllocation.
var COUNT = 0x4141;   // >= (N + 1) / 8 so `a.length = N + 1` stays Contiguous.

// Fill the structure space with live Structures so that the Structure allocated for step 1 takes
// the lowest free cell and no cell below it is free when the collector runs in step 3.
var liveStructures = [];
for (var i = 0; i < 8000; i++) {
    var o = {};
    o["p" + i] = i;
    liveStructures.push(o);
}

var keep = [];
for (var k = 0; k < 4; k++)
    keep.push(new ArrayBuffer(2 * 1024 * 1024 + 4096 * k));
for (var k = 0; k < 8; k++)
    keep.push(new Array(L + 2));

var p1 = Object.create(Array.prototype);
var p2 = Object.create(Array.prototype);
Object.setPrototypeOf({}, p1);      // Warm up the BecomePrototype transitions for p1 and p2 so that
Object.setPrototypeOf({}, p2);      // they are not created while S_i is being allocated.

var e = new Array(L + 2);
var a = new Array(N);

e[0] = {};
for (var i = 1; i < L + 2; i++)
    e[i] = i;

a[0] = { toString() { inCallback(); return "x"; } };
for (var i = 1; i < COUNT; i++)
    a[i] = i;

e.length = L + 3;           // Realloc-grow e, freeing its old block: an exact-size hole below a.

// Push freed PreciseAllocations through ASan's 256MB FIFO quarantine so they can be reused.
function flushQuarantine(bytes)
{
    var sz = 2 * 1024 * 1024;   // Larger than a's butterfly, so these never land in its hole.
    var ab = new ArrayBuffer(sz);
    for (var freed = 0; freed < bytes; freed += sz)
        ab = ab.transfer(sz + 16 * ((freed / sz) & 1 ? 1 : 2));
    return ab;
}

// Overwrite native frames below us that may still hold a copy of S_i.
function scrub(n) { if (n > 0) return scrub(n - 1) + 1; return 0; }

var callbackRan = false;
var hold;
function inCallback()
{
    Object.setPrototypeOf(a, p2);
    scrub(600);
    gc();
    a.length = N + 1;
    hold = flushQuarantine(320 * 1024 * 1024);
    a.length = L;
    a.length = 2 ** 31;
    a.length = N;
    callbackRan = true;
}

gc();
Object.setPrototypeOf(a, p1);
scrub(600);

var actual = a.join(",");

if (!callbackRan)
    throw new Error("toString callback did not complete");
if (a.length !== N)
    throw new Error("length was not restored: " + a.length);

var parts = ["x"];
for (var i = 1; i < N; i++) {
    var v = a[i];
    parts.push(v === undefined || v === null ? "" : String(v));
}
var expected = parts.join(",");

if (actual !== expected) {
    throw new Error("join mismatch: got " + actual.length + " chars, expected " + expected.length
        + " chars");
}

(function () {
    var b = [{ toString() { return "A"; } }, "b", 3, { toString() { return "D"; } }, 5];
    var got = b.join("-");
    if (got !== "A-b-3-D-5")
        throw new Error("benign re-entry join mismatch: " + got);
})();

(function () {
    var c = [{ toString() { c[1] = "grown"; c.push(7); return "A"; } }, "b"];
    var got = c.join("-");
    if (got !== "A-grown")
        throw new Error("butterfly-moved join mismatch: " + got);
})();

(function () {
    var d = [{ toString() { Object.setPrototypeOf(d, Object.create(Array.prototype)); return "A"; } }, "b"];
    var got = d.join("-");
    if (got !== "A-b")
        throw new Error("prototype-transition join mismatch: " + got);
})();
