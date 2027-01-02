//@ requireOptions("--useConcurrentJIT=false")

function shouldBe(actual, expected, message)
{
    if (actual !== expected)
        throw new Error(`${message}: expected ${expected} but got ${actual}`);
}

class A { }
class B { }
class C extends A { }

function test(value, constructor)
{
    return value instanceof constructor;
}
noInline(test);

const a = new A;
const c = new C;

// The IC sees each structure with more than one prototype, so there is no common prototype to speculate on.
for (let i = 0; i < testLoopCount; ++i) {
    shouldBe(test(a, A), true, "a instanceof A");
    shouldBe(test(a, B), false, "a instanceof B");
    shouldBe(test(c, A), true, "c instanceof A");
    shouldBe(test(c, B), false, "c instanceof B");
    shouldBe(test(c, C), true, "c instanceof C");
}

// Speculating on one of the prototypes would exit and recompile over and over.
// Without the DFG, this function returns a large number.
const compiles = numberOfDFGCompiles(test);
if (compiles < 1000000 && compiles > 3)
    throw new Error("too many DFG compiles: " + compiles);

// A change of the prototype chain is still observed.
Object.setPrototypeOf(C.prototype, B.prototype);
shouldBe(test(c, A), false, "c instanceof A after the change");
shouldBe(test(c, B), true, "c instanceof B after the change");
shouldBe(test(c, C), true, "c instanceof C after the change");
shouldBe(test(a, A), true, "a instanceof A after the change");
