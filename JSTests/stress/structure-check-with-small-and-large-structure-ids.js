// Structure checks against StructureIDs of every size: the JIT tiers compare some with immediates and materialize others.

function shouldBe(actual, expected)
{
    if (actual !== expected)
        throw new Error("bad value: " + actual + ", expected " + expected);
}

// Every object gets a Structure of its own. Together they take more than 16MB of the structure heap.
const count = 180000;
var objects = [];
for (var i = 0; i < count; ++i) {
    var object = { shared: -i };
    object["own" + i] = i;
    objects.push(object);
}

var indices = [];
for (var i = 0; i < count; i = i * 2 + 1)
    indices.push(i);
for (var i = count - 4; i < count; ++i)
    indices.push(i);

// A getter for each sampled object, monomorphic on that object's Structure.
var getters = indices.map((index) => {
    var getter = new Function("object", "return object.own" + index + ";");
    noInline(getter);
    return getter;
});

function getShared(object)
{
    return object.shared;
}
noInline(getShared);

// Sees three Structures, the last one from beyond the first 16MB.
function getSharedOfFew(object)
{
    return object.shared;
}
noInline(getSharedOfFew);
var few = [indices[9], indices[16], indices[indices.length - 1]];

for (var iteration = 0; iteration < testLoopCount; ++iteration) {
    for (var i = 0; i < indices.length; ++i) {
        shouldBe(getters[i](objects[indices[i]]), indices[i]);
        shouldBe(getShared(objects[indices[i]]), -indices[i]);
    }
    for (var index of few)
        shouldBe(getSharedOfFew(objects[index]), -index);
}

// Every check fails now: each getter sees the objects with the other Structures.
for (var i = 0; i < indices.length; ++i) {
    for (var j = 0; j < indices.length; ++j) {
        shouldBe(getters[i](objects[indices[j]]), i == j ? indices[i] : undefined);
        shouldBe(getShared(objects[indices[j]]), -indices[j]);
        shouldBe(getSharedOfFew(objects[indices[j]]), -indices[j]);
    }
}
