function shouldBe(actual, expected)
{
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

fullGC();

shouldBe(g.next().value, 11);

var agFirst;
var agError;
ag.next().then((result) => { agFirst = result; }, (error) => { agError = error; });
resolveAsyncFn1(100);
drainMicrotasks();

if (agError)
    throw agError;
if (afError)
    throw afError;
shouldBe(agFirst.value, 11);
shouldBe(agFirst.done, false);

$vm.enableDebuggerModeWhenIdle();
fullGC();
