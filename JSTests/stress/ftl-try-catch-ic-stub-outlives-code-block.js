//@ requireOptions("--destroy-vm")

function getter() {
    return 0;
}
noInline(getter);

function get(object, value) {
    const live = value + 1;
    try {
        return object.f;
    } catch {
        return live;
    }
}
noInline(get);

const prototype = Object.defineProperty({}, "f", { get: getter, configurable: true });
const objects = [Object.create(prototype), { f: 0 }, { g: 0, f: 0 }];
for (let i = 0; i < testLoopCount; ++i)
    get(objects[i % objects.length], i);

// Reset the IC, so that its stub is still waiting for a GC when the VM destroys the CodeBlock.
delete prototype.f;
