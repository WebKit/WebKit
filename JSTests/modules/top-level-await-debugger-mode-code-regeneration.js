//@ skip if $secAccel4Removed

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error("Expected " + expected + ", got " + actual);
}

var a = 10;
var b = { value: 20 };
let c = "thirty";
var d = 40;
const capture = () => a + b.value;

$vm.enableDebuggerModeWhenIdle();
await new Promise(resolve => setTimeout(resolve, 0));

shouldBe(a, 10);
shouldBe(b.value, 20);
shouldBe(c, "thirty");
shouldBe(d, 40);
shouldBe(capture(), 30);
