// DataView.prototype.byteLength and byteOffset return 0, rather than throwing, when the
// view is detached or out of bounds. https://github.com/tc39/ecma262/pull/3972

function shouldBe(actual, expected, message) {
    if (actual !== expected)
        throw new Error(`${message}: expected ${expected} but got ${actual}`);
}

function shouldThrowTypeError(func, message) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof TypeError))
        throw new Error(`${message}: expected a TypeError but got ${error}`);
}

// Each scenario gets its own functions, so that one scenario's profiling and exits don't affect another.
function makeReaders() {
    const readers = {
        byteLength: new Function("view", "return view.byteLength;"),
        byteOffset: new Function("view", "return view.byteOffset;"),
    };
    noInline(readers.byteLength);
    noInline(readers.byteOffset);
    return readers;
}

function check(readers, view, byteLength, byteOffset, message) {
    for (let i = 0; i < testLoopCount; ++i) {
        shouldBe(readers.byteLength(view), byteLength, `${message} byteLength`);
        shouldBe(readers.byteOffset(view), byteOffset, `${message} byteOffset`);
    }
}

function checkMethodsThrow(view, message) {
    shouldThrowTypeError(() => view.getInt8(0), `${message} getInt8`);
    shouldThrowTypeError(() => view.setInt8(0, 1), `${message} setInt8`);
}

// Detached, fixed-length buffer.
{
    const readers = makeReaders();
    const buffer = new ArrayBuffer(16);
    const view = new DataView(buffer, 4, 8);
    check(readers, view, 8, 4, "before detach");
    transferArrayBuffer(buffer);
    check(readers, view, 0, 0, "after detach");
    checkMethodsThrow(view, "after detach");
}

// Detached, resizable buffer.
{
    const readers = makeReaders();
    const buffer = new ArrayBuffer(16, { maxByteLength: 32 });
    const view = new DataView(buffer, 4, 8);
    check(readers, view, 8, 4, "before resizable detach");
    transferArrayBuffer(buffer);
    check(readers, view, 0, 0, "after resizable detach");
    checkMethodsThrow(view, "after resizable detach");
}

// Fixed-length view on a resizable buffer.
{
    const readers = makeReaders();
    const buffer = new ArrayBuffer(16, { maxByteLength: 32 });
    const view = new DataView(buffer, 4, 8);
    check(readers, view, 8, 4, "fixed-length, in bounds");
    buffer.resize(11);
    check(readers, view, 0, 0, "fixed-length, end out of bounds");
    checkMethodsThrow(view, "fixed-length, end out of bounds");
    buffer.resize(12);
    check(readers, view, 8, 4, "fixed-length, back in bounds");
}

// Length-tracking view on a resizable buffer.
{
    const readers = makeReaders();
    const buffer = new ArrayBuffer(16, { maxByteLength: 32 });
    const view = new DataView(buffer, 4);
    check(readers, view, 12, 4, "length-tracking, in bounds");
    buffer.resize(4);
    check(readers, view, 0, 4, "length-tracking, empty but in bounds");
    buffer.resize(3);
    check(readers, view, 0, 0, "length-tracking, out of bounds");
    checkMethodsThrow(view, "length-tracking, out of bounds");
    buffer.resize(32);
    check(readers, view, 28, 4, "length-tracking, back in bounds");
}

// Receivers that are not DataViews still throw.
for (const name of ["byteLength", "byteOffset"]) {
    const getter = Object.getOwnPropertyDescriptor(DataView.prototype, name).get;
    for (const receiver of [undefined, null, 1, {}, new ArrayBuffer(8), new Uint8Array(8), DataView.prototype])
        shouldThrowTypeError(() => getter.call(receiver), `${name} getter on an incompatible receiver`);
}
