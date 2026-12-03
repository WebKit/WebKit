fullGC();

shouldBe(g.next(100).value, 11 + 12 + 13 + 14 + 15 + 100);
let last = g.next();
shouldBe(last.value, 11 + 12 + 13 + 14 + 15);
shouldBe(last.done, true);

var agSecond;
var agThird;
ag.next(100).then((result) => { agSecond = result; }, (error) => { agError = error; });
ag.next().then((result) => { agThird = result; }, (error) => { agError = error; });
resolveAsyncFn2(200);
drainMicrotasks();

if (agError)
    throw agError;
if (afError)
    throw afError;
shouldBe(agSecond.value, 11 + 12 + 13 + 14 + 15 + 100);
shouldBe(agSecond.done, false);
shouldBe(agThird.value, 11 + 12 + 13 + 14 + 15);
shouldBe(agThird.done, true);
shouldBe(afResult, 11 + 12 + 13 + 14 + 15 + 100 + 200);
