// META: title=A canvas uses a font that loads after ctx.font is set
// META: global=window,dedicatedworker

promise_test(async t => {
    const fonts = self.document ? document.fonts : self.fonts;
    const face = new FontFace("LateFont", "url(/fonts/Ahem.ttf)");
    fonts.add(face);
    t.add_cleanup(() => { fonts.delete(face); });

    const ctx = new OffscreenCanvas(100, 100).getContext("2d");
    ctx.font = "50px LateFont, serif";
    ctx.measureText("iiii");
    ctx.save();
    ctx.letterSpacing = "10px";

    await face.load();

    assert_equals(ctx.measureText("iiii").width, 240, "width after loading");
    ctx.restore();
    assert_equals(ctx.measureText("iiii").width, 200, "width after restoring the state that was saved before loading");
}, "Loading a font updates the current state and the saved states");
