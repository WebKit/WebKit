// Every literal starts with its own property, so its first evaluation creates a chain of
// Structure transitions and its second evaluation follows that chain.
const keys = Array.from({ length: 300 }, (_, i) => `p${i}`);
const create = new Function("key", `return { [key]: 0, ${keys.map((key, i) => `${key}: ${i}`).join(", ")} };`);

for (let i = 0; i < 150; ++i) {
    const key = Symbol();
    for (let j = 0; j < 2; ++j) {
        const result = create(key).p299;
        if (result !== 299)
            throw new Error(`Bad result: ${result}`);
    }
}
