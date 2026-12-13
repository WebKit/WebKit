//@ skip if $useCompressedHeap

function workload() {
    function shouldBe(actual, expected) {
        if (actual !== expected)
            throw new Error('bad value: ' + actual + ', expected: ' + expected);
    }

    function loadTyped(array, index) { return array[index]; }
    noInline(loadTyped);
    function storeTyped(array, index, value) { array[index] = value; }
    noInline(storeTyped);
    function loadIndexed(array, index) { return array[index]; }
    noInline(loadIndexed);
    function loadString(string, index) { return string[index]; }
    noInline(loadString);
    function inString(string, index) { return index in Object(string); }
    noInline(inString);
    function loadLength(object) { return object.length; }
    noInline(loadLength);
    function megamorphicLoad(object) { return object.target; }
    noInline(megamorphicLoad);
    function megamorphicStore(object, value) { object.target = value; }
    noInline(megamorphicStore);
    function megamorphicIn(object) { return 'target' in object; }
    noInline(megamorphicIn);

    const typed = new Int32Array(16);
    const doubles = [1.5, 2.5, 3.5];
    const string = 'abcdefghijklmnop';
    const shapes = [];
    for (let i = 0; i < 64; ++i) {
        const object = { target: i };
        object['p' + i] = i;
        shapes.push(object);
    }

    for (let i = 0; i < testLoopCount; ++i) {
        const index = i & 15;
        storeTyped(typed, index, i);
        shouldBe(loadTyped(typed, index), i);
        shouldBe(loadIndexed(doubles, i % 3), doubles[i % 3]);
        shouldBe(loadString(string, index), string.charAt(index));
        shouldBe(inString(string, index), true);
        shouldBe(loadLength(doubles), 3);
        shouldBe(loadLength(string), 16);

        const object = shapes[i & 63];
        megamorphicStore(object, i);
        shouldBe(megamorphicLoad(object), i);
        shouldBe(megamorphicIn(object), true);
    }
}

const source = `${workload.toString()}
let result = 'ok';
try {
    workload();
} catch (error) {
    result = String(error);
}
$262.agent.report(result);
$262.agent.leaving();
`;

const numberOfAgents = 2;
for (let i = 0; i < numberOfAgents; ++i)
    $.agent.start(source);

workload();

let reports = 0;
while (reports < numberOfAgents) {
    const report = $262.agent.getReport();
    if (report === null) {
        $262.agent.sleep(1);
        continue;
    }
    if (report !== 'ok')
        throw new Error(report);
    ++reports;
}
