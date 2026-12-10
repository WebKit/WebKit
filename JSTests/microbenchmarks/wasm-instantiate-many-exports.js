// Instantiating a module makes a WebAssemblyFunction, and so a NativeExecutable, for each exported function.
function leb(value) {
    let bytes = [];
    do {
        let byte = value & 0x7f;
        value >>>= 7;
        if (value)
            byte |= 0x80;
        bytes.push(byte);
    } while (value);
    return bytes;
}

function section(id, contents) {
    return [id, ...leb(contents.length), ...contents];
}

function vector(items) {
    return [...leb(items.length), ...items.flat()];
}

function string(text) {
    return vector(Array.from(text, (c) => c.charCodeAt(0)));
}

function moduleWithExports(count) {
    let functions = [];
    for (let i = 0; i < count; ++i)
        functions.push(i);
    const typeSection = section(1, vector([[0x60, 0x00, 0x01, 0x7f]])); // () -> i32
    const functionSection = section(3, vector(functions.map(() => [0x00])));
    const exportSection = section(7, vector(functions.map((i) => [...string("f" + i), 0x00, ...leb(i)])));
    const codeSection = section(10, vector(functions.map((i) => {
        const body = [0x00, 0x41, ...leb(i), 0x0b]; // no locals; i32.const i; end
        return [...leb(body.length), ...body];
    })));
    return new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, ...typeSection, ...functionSection, ...exportSection, ...codeSection]);
}

function test() {
    const numberOfExports = 64;
    const module = new WebAssembly.Module(moduleWithExports(numberOfExports));
    let count = 0;
    for (let i = 0; i < 2000; ++i) {
        const instance = new WebAssembly.Instance(module);
        count += instance.exports.f63();
    }
    return count;
}

const result = test();
if (result !== 2000 * 63)
    throw new Error("Bad result: " + result);
