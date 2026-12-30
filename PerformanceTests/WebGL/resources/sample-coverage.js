// The benchmarks draw to a 4x multisampled default framebuffer (antialias: true) and measure the
// cost of the state that makes a multisampled draw apply a coverage mask: GL_SAMPLE_COVERAGE with a
// value that clears samples, and GL_SAMPLE_ALPHA_TO_COVERAGE. An implementation may need another
// shader or pipeline for that state, which costs a compile the first time and a switch every time
// the state changes.
//
// The switch benchmarks measure the switches. Each run clears the 64x64 drawing buffer and draws
// 64 quads with one program, one quad on each 8x8 pixel tile, with a color unique to the run and
// the tile. Every second quad is drawn with the state:
//
//  - none: no state, the baseline.
//  - sample-coverage: GL_SAMPLE_COVERAGE is enabled with sampleCoverage(0.5) for every second quad
//    and disabled for the others.
//  - sample-coverage-value: GL_SAMPLE_COVERAGE stays enabled. sampleCoverage() is 0.5 for every
//    second quad and 1.0 for the others.
//  - alpha-to-coverage: GL_SAMPLE_ALPHA_TO_COVERAGE is enabled for every second quad and disabled
//    for the others. The quads are opaque, so it clears no samples.
//
// The first-draw benchmarks measure the compiles. Each run compiles and links a program whose
// sources are unique to the run and the page load, so no shader or pipeline cache, not even
// Metal's cache on disk, has seen them, then draws two quads with it, the second with the state.
//
// The first-use benchmarks measure the compiles that the first draws of a linked program wait
// for. setup() compiles and links a program for each run, with sources unique to the run and the
// page load, and each run draws the two quads with its own program, which it uses for the first
// time. The compiles that an implementation does when it links a program are not measured.
//
// Coverage 0.5 keeps 2 of the 4 samples, so a quad drawn with it resolves to half its color over
// the black clear color. The quads are aligned to pixels, so every sample of a pixel is either
// inside a quad or outside it.
(function () {
"use strict";

const size = 64;
const tileSize = 8;
const tilesPerRow = size / tileSize;
const tileCount = tilesPerRow * tilesPerRow;
const tolerance = 2;

const vertexShader = `attribute vec2 aPosition;
uniform vec2 uTile;
void main() {
    // aPosition covers clip space. Scale it to one tile and move it to tile uTile.
    vec2 corner = aPosition * 0.5 + 0.5;
    gl_Position = vec4((uTile + corner) * ${(2 / tilesPerRow).toFixed(4)} - 1.0, 0.0, 1.0);
}`;

const fragmentShader = `precision mediump float;
uniform vec4 uColor;
void main() {
    gl_FragColor = uColor;
}`;

function tilePosition(tile)
{
    return [tile % tilesPerRow, Math.floor(tile / tilesPerRow)];
}

function stateDescription(state)
{
    return {
        "none": "no state change",
        "sample-coverage": "GL_SAMPLE_COVERAGE enabled with sampleCoverage(0.5) for every second quad and disabled for the others",
        "sample-coverage-value": "GL_SAMPLE_COVERAGE enabled and sampleCoverage(0.5) for every second quad and sampleCoverage(1.0) for the others",
        "alpha-to-coverage": "GL_SAMPLE_ALPHA_TO_COVERAGE enabled for every second quad and disabled for the others, with opaque quads",
    }[state];
}

// Sets the state for a quad, which is drawn with the state when on is true.
function setState(gl, state, on)
{
    switch (state) {
    case "none":
        break;
    case "sample-coverage":
        if (on)
            gl.enable(gl.SAMPLE_COVERAGE);
        else
            gl.disable(gl.SAMPLE_COVERAGE);
        break;
    case "sample-coverage-value":
        gl.sampleCoverage(on ? 0.5 : 1.0, false);
        break;
    case "alpha-to-coverage":
        if (on)
            gl.enable(gl.SAMPLE_ALPHA_TO_COVERAGE);
        else
            gl.disable(gl.SAMPLE_ALPHA_TO_COVERAGE);
        break;
    }
}

function initializeState(gl, state)
{
    gl.sampleCoverage(0.5, false);
    if (state == "sample-coverage-value")
        gl.enable(gl.SAMPLE_COVERAGE);
}

function halvesColor(state, on)
{
    return on && (state == "sample-coverage" || state == "sample-coverage-value");
}

function expectedColorInto(color, halved, out)
{
    for (let c = 0; c < 3; ++c)
        out[c] = halved ? color[c] / 2 : color[c];
    out[3] = 255;
    return out;
}

function verifyImage(gl, label, expectedPixel)
{
    const pixels = new Uint8Array(size * size * 4);
    gl.readPixels(0, 0, size, size, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    const expected = new Uint8Array(size * size * 4);
    const pixel = [0, 0, 0, 0];
    for (let y = 0; y < size; ++y) {
        for (let x = 0; x < size; ++x) {
            expectedPixel(x, y, pixel);
            expected.set(pixel, (y * size + x) * 4);
        }
    }
    WebGLBench.verifyPixels(label, pixels, expected, size, tolerance);
}

function probePixel(gl, label, x, y, expected)
{
    const pixel = new Uint8Array(4);
    gl.readPixels(x, y, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, pixel);
    WebGLBench.verifyPixels(label, pixel, expected, 1, tolerance);
}

const attributes = { alpha: false, depth: false, stencil: false, antialias: true, preserveDrawingBuffer: false };

// options: { state }.
window.runSampleCoverageSwitch = function (options) {
    const state = options.state;
    let tileLocation;
    let colorLocation;
    const color = [0, 0, 0, 0];

    function expectedPixel(n, x, y, out)
    {
        const tile = Math.floor(y / tileSize) * tilesPerRow + Math.floor(x / tileSize);
        return expectedColorInto(WebGLBench.colorInto(n, tile, color), halvesColor(state, tile % 2 == 1), out);
    }

    // The draws are cheap, so each run does several before the probe.
    WebGLBench.repeatCount = 4;

    WebGLBench.run({
        description: "Measures clearing a " + size + "x" + size + " 4x multisampled default framebuffer and drawing "
            + tileCount + " " + tileSize + "x" + tileSize + " quads to it with one program, with " + stateDescription(state) + ".",
        canvasSize: size,
        contextAttributes: attributes,
        setup(gl) {
            const program = WebGLBench.createProgram(gl, vertexShader, fragmentShader, ["aPosition"]);
            tileLocation = gl.getUniformLocation(program, "uTile");
            colorLocation = gl.getUniformLocation(program, "uColor");
            WebGLBench.bindFullscreenQuad(gl);
            gl.bindFramebuffer(gl.FRAMEBUFFER, null);
            gl.viewport(0, 0, size, size);
            gl.clearColor(0, 0, 0, 1);
            initializeState(gl, state);
        },
        iteration(gl, n) {
            setState(gl, state, false);
            gl.clear(gl.COLOR_BUFFER_BIT);
            for (let tile = 0; tile < tileCount; ++tile) {
                setState(gl, state, tile % 2 == 1);
                gl.uniform2fv(tileLocation, tilePosition(tile));
                WebGLBench.colorInto(n, tile, color);
                gl.uniform4f(colorLocation, color[0] / 255, color[1] / 255, color[2] / 255, 1);
                gl.drawArrays(gl.TRIANGLES, 0, 6);
            }
        },
        probe(gl, n) {
            // The center of the last tile, which is drawn with the state.
            const tile = tileCount - 1;
            const [x, y] = tilePosition(tile);
            const expected = [0, 0, 0, 0];
            probePixel(gl, "Tile " + tile, x * tileSize + tileSize / 2, y * tileSize + tileSize / 2,
                expectedColorInto(WebGLBench.color(n, tile), halvesColor(state, true), expected));
        },
        verify(gl, n) {
            WebGLBench.verifyContextAttributes(gl, { antialias: true });
            verifyImage(gl, "Tiles", (x, y, out) => expectedPixel(n, x, y, out));
        }
    });
};

// The color of run n is a constant of its fragment shader.
function fragmentShaderFor(n)
{
    const color = WebGLBench.color(n, 0).map(value => (value / 255).toFixed(6));
    return `precision mediump float;
void main() {
    gl_FragColor = vec4(${color.join(", ")});
}`;
}

function createProgramFor(gl, n)
{
    return WebGLBench.createProgram(gl, WebGLBench.uniqueToPageLoad(vertexShader, false),
        WebGLBench.uniqueToPageLoad(fragmentShaderFor(n), true), ["aPosition"]);
}

// Draws the two quads of the first-draw and first-use benchmarks with program.
function drawTwoQuads(gl, state, program)
{
    setState(gl, state, false);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.useProgram(program);
    const tileLocation = gl.getUniformLocation(program, "uTile");
    for (let tile = 0; tile < 2; ++tile) {
        setState(gl, state, tile == 1);
        gl.uniform2fv(tileLocation, tilePosition(tile));
        gl.drawArrays(gl.TRIANGLES, 0, 6);
    }
}

function expectedTwoQuadsPixel(state, n, x, y, out)
{
    if (x >= 2 * tileSize || y >= tileSize)
        return expectedColorInto([0, 0, 0, 255], false, out);
    return expectedColorInto(WebGLBench.color(n, 0), halvesColor(state, x >= tileSize), out);
}

function probeTwoQuads(gl, state, n)
{
    const expected = [0, 0, 0, 0];
    probePixel(gl, "Second quad", tileSize + tileSize / 2, tileSize / 2,
        expectedColorInto(WebGLBench.color(n, 0), halvesColor(state, true), expected));
}

function twoQuadsStateDescription(state)
{
    return {
        "none": "with no state change",
        "sample-coverage": "the second with GL_SAMPLE_COVERAGE enabled and sampleCoverage(0.5)",
        "alpha-to-coverage": "the second with GL_SAMPLE_ALPHA_TO_COVERAGE enabled, with opaque quads",
    }[state];
}

function setupTwoQuads(gl, state)
{
    WebGLBench.bindFullscreenQuad(gl);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.viewport(0, 0, size, size);
    gl.clearColor(0, 0, 0, 1);
    initializeState(gl, state);
}

// options: { state }.
window.runSampleCoverageFirstUse = function (options) {
    const state = options.state;
    // Enough programs for the runs of the measurement, which take at least about 1 ms each.
    const programCount = 600;
    const programs = [];

    WebGLBench.run({
        description: "Measures drawing two " + tileSize + "x" + tileSize + " quads to a " + size + "x" + size
            + " 4x multisampled default framebuffer with a linked program that has not drawn before, "
            + twoQuadsStateDescription(state) + ". The programs are compiled and linked before the measurement.",
        canvasSize: size,
        contextAttributes: attributes,
        setup(gl) {
            setupTwoQuads(gl, state);
            for (let n = 0; n < programCount; ++n)
                programs.push(createProgramFor(gl, n));
        },
        iteration(gl, n) {
            if (n >= programCount)
                throw new Error("Run " + n + " has no program left; increase programCount.");
            drawTwoQuads(gl, state, programs[n]);
            gl.deleteProgram(programs[n]);
            programs[n] = null;
        },
        probe(gl, n) {
            probeTwoQuads(gl, state, n);
        },
        verify(gl, n) {
            WebGLBench.verifyContextAttributes(gl, { antialias: true });
            verifyImage(gl, "Quads", (x, y, out) => expectedTwoQuadsPixel(state, n, x, y, out));
        }
    });
};

// options: { state }.
window.runSampleCoverageFirstDraw = function (options) {
    const state = options.state;

    WebGLBench.run({
        description: "Measures compiling and linking a program with sources unique to each run and page load, then drawing two "
            + tileSize + "x" + tileSize + " quads with it to a " + size + "x" + size + " 4x multisampled default framebuffer, "
            + twoQuadsStateDescription(state) + ".",
        canvasSize: size,
        contextAttributes: attributes,
        setup(gl) {
            setupTwoQuads(gl, state);
        },
        iteration(gl, n) {
            const program = createProgramFor(gl, n);
            drawTwoQuads(gl, state, program);
            gl.deleteProgram(program);
        },
        probe(gl, n) {
            probeTwoQuads(gl, state, n);
        },
        verify(gl, n) {
            WebGLBench.verifyContextAttributes(gl, { antialias: true });
            verifyImage(gl, "Quads", (x, y, out) => expectedTwoQuadsPixel(state, n, x, y, out));
        }
    });
};
})();
