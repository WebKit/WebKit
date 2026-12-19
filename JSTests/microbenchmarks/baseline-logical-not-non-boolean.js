function test(values, results, iterations) {
    for (let i = 0; i < iterations; ++i)
        results[i & 7] = !values[i & 7];
}
noInline(test);
noDFG(test);

const values = ["a", "", {}, null, [], undefined, 1, 0];
const results = new Array(values.length).fill(false);
test(values, results, 5e6);

if (results.join() !== "false,true,false,true,false,true,false,true")
    throw new Error(`bad results: ${results}`);
