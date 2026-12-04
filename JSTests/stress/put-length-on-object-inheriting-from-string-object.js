// "length" of a String object is read-only without being in the structure, so a put of it on an inheriting object
// must not become a transition, even when the DFG knows the structure and the transition already exists.
const prototype = new String("a");
Object.defineProperty(Object.create(prototype), "length", { value: 1, writable: true, enumerable: true, configurable: true });

function test() {
    const object = Object.create(prototype);
    object.length = 5;
    return object;
}
noInline(test);

for (let i = 0; i < testLoopCount; ++i) {
    const object = test();
    if (Object.hasOwn(object, "length") || object.length !== 1)
        throw new Error("length should not have been written");
}
