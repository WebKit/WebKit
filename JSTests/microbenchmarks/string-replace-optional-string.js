function stripBase(path, base) {
    if (base)
        path = path.replace(base, "");
    return path;
}
noInline(stripBase);

let length = 0;
for (let i = 0; i < 1e6; ++i)
    length += stripBase("/api/v1/users", i & 1 ? "/api" : undefined).length;
if (length !== 11000000)
    throw new Error(`bad length: ${length}`);
