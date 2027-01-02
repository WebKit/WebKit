const rules = [[/^\d+/, "#"], [/"/g, "'"], [/[(){}]/g, ""], [/\s+$/, ""]];

function applyRules(string) {
    for (const [regExp, replacement] of rules)
        string = string.replace(regExp, replacement);
    return string;
}
noInline(applyRules);

const inputs = ["/api/v1/users", "/api/v1/posts", "/api/v1/comments", "/api/v1/tags  "];
let length = 0;
for (let i = 0; i < 2e5; ++i)
    length += applyRules(inputs[i & 3]).length;
if (length !== 2700000)
    throw new Error(`bad length: ${length}`);
