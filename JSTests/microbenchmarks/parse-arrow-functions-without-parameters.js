let body = "let f;\n";
for (let i = 0; i < 200; ++i)
    body += `f = () => ${i};\n`;
body += "return f();";

// Make each source unique, so that it is not found in the code cache.
const seed = Math.random();
let result = 0;
for (let i = 0; i < 300; ++i)
    result += new Function(`/* ${seed} ${i} */ ${body}`)();

if (result !== 199 * 300)
    throw new Error("bad result: " + result);
