function create(string) {
    var object = new String(string);
    object.isEscaped = true;
    object.callbacks = undefined;
    return object;
}
noInline(create);

var last;
for (var i = 0; i < 2e5; ++i)
    last = create("abc");

if (last.isEscaped !== true || last.length !== 3)
    throw new Error("bad result");
