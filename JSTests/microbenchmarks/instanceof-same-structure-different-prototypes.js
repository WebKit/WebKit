class A { }
class B { }
class C { }
class D { }

function countMatches(value, constructors)
{
    let count = 0;
    for (let i = 0; i < constructors.length; ++i) {
        if (value instanceof constructors[i])
            ++count;
    }
    return count;
}
noInline(countMatches);

const constructors = [A, B, C, D];
const value = new A;

let result = 0;
for (let i = 0; i < 1e6; ++i)
    result += countMatches(value, constructors);

if (result !== 1e6)
    throw new Error("bad result: " + result);
