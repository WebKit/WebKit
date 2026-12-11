class Identity {
    constructor(object) { return object; }
}

class Wrapper extends Identity {
    #impl;
    constructor(object) {
        super(object);
        this.#impl = 1;
    }
    static get(object) { return object.#impl; }
}
noInline(Wrapper.get);

const objects = [new Proxy({}, {}), { a: 1 }, { b: 1 }, { c: 1 }];
for (const object of objects)
    new Wrapper(object);

let count = 0;
for (let i = 0; i < 2e6; ++i)
    count += Wrapper.get(objects[i & 3]);

if (count !== 2e6)
    throw new Error("bad result: " + count);
