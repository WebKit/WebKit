importScripts("../../../resources/testharness.js");

const request = new XMLHttpRequest();
request.open("GET", "../../../resources/Ahem.ttf", false);
request.responseType = "arraybuffer";
request.send();
const fontURL = new FileReaderSync().readAsDataURL(new Blob([request.response], { type: "font/ttf" }));

function contextWithFont(family)
{
    self.fonts.add(new FontFace(family, `url("${fontURL}")`));
    const context = new OffscreenCanvas(200, 50).getContext("2d");
    context.font = `50px ${family}, serif`;
    return context;
}

test(() => {
    const context = contextWithFont("MeasuredFont");
    assert_equals(context.measureText("iiii").width, 200);
}, "measureText()");

test(() => {
    const context = contextWithFont("DrawnFont");
    context.fillText("iiii", 0, 40);
    // Every glyph in Ahem is a square, so the text covers this pixel between the stems of a real "i".
    assert_equals(context.getImageData(195, 25, 1, 1).data[3], 255);
}, "fillText()");

done();
