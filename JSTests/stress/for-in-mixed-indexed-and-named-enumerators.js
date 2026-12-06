function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("bad value: " + actual + " expected: " + expected);
}

function keys(object) {
    let result = "";
    for (let key in object)
        result += key + ":" + object[key] + ",";
    return result;
}
noInline(keys);

function keysWithMutation(object) {
    let seen = "";
    for (let key in object) {
        seen += key;
        if (key === "a") {
            delete object.b;
            object.d = 4;
        }
    }
    return seen;
}
noInline(keysWithMutation);

const proto = { inherited: "p" };
const plainObj = { x: 1, y: 2 };
const singlePropObj = { z: 3 };
const arrayObj = [10, 1, 2];
const withProto = Object.create(proto);
withProto.own = 5;
const arrayWithNamed = [7];
arrayWithNamed.named = 8;
const emptyObj = {};

for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(keys(plainObj), "x:1,y:2,");
    shouldBe(keys(arrayObj), "0:10,1:1,2:2,");
    shouldBe(keys(singlePropObj), "z:3,");
    shouldBe(keys(withProto), "own:5,inherited:p,");
    shouldBe(keys(arrayWithNamed), "0:7,named:8,");
    shouldBe(keys(emptyObj), "");

    shouldBe(keysWithMutation(arrayObj), "012");
    shouldBe(keysWithMutation(withProto), "owninherited");
    shouldBe(keysWithMutation({ a: 1, b: 2, c: 3 }), "ac");
}
