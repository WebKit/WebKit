//@ skip if $secAccel4Removed

function shouldThrow(func, errorType) {
    let error;
    try {
        func();
    } catch (e) {
        error = e;
    }
    if (!(error instanceof errorType))
        throw new Error(`Expected ${errorType.name} but got ${error}`);
}

var leaked;

let constructor = {
    [Symbol.species]: function (receiver) {
        leaked = receiver;
        return /a/g;
    }
};
let flags = "g";
let lastIndex = 0;
let matchAll = RegExp.prototype[Symbol.matchAll];

shouldThrow(() => matchAll("a"), TypeError);

if (leaked !== undefined) {
    shouldThrow(() => Object.setPrototypeOf(leaked, { inheritedOnly: 42 }), TypeError);
    if (Reflect.setPrototypeOf(leaked, { inheritedOnly: 42 }))
        throw new Error("Reflect.setPrototypeOf should fail on the global lexical environment");
}

function readInheritedOnly() {
    return inheritedOnly;
}
shouldThrow(readInheritedOnly, ReferenceError);
