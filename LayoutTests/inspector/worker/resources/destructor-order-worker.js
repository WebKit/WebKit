let retained = [];
let nestedWorker = null;

function createWebGLProgram(contextType) {
    let canvas = new OffscreenCanvas(10, 10);
    let context = canvas.getContext(contextType);
    if (!context)
        return;

    let vertexShader = context.createShader(context.VERTEX_SHADER);
    context.shaderSource(vertexShader, "void main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }");
    context.compileShader(vertexShader);

    let fragmentShader = context.createShader(context.FRAGMENT_SHADER);
    context.shaderSource(fragmentShader, "void main() { gl_FragColor = vec4(1.0, 0.0, 0.0, 1.0); }");
    context.compileShader(fragmentShader);

    let program = context.createProgram();
    context.attachShader(program, vertexShader);
    context.attachShader(program, fragmentShader);
    context.linkProgram(program);
    context.useProgram(program);

    retained.push(canvas, context, vertexShader, fragmentShader, program);
}

function createCanvas2DAndTimers() {
    let canvas = new OffscreenCanvas(10, 10);
    let context = canvas.getContext("2d");
    if (context) {
        context.fillStyle = "red";
        context.fillRect(0, 0, 10, 10);
        retained.push(canvas, context);
    }

    setTimeout(() => { }, 10000);
    setInterval(() => { }, 10000);
    queueMicrotask(() => { });
    addEventListener("error", () => { });
}

onmessage = (event) => {
    if (event.data === "close") {
        self.close();
        return;
    }

    let {mode} = event.data;
    if (mode === "webgl" || mode === "webgl2") {
        createWebGLProgram(mode);
        setTimeout(() => { }, 10000);
        addEventListener("error", () => { });
        postMessage("Ready");
    } else if (mode === "2d-and-timers") {
        createCanvas2DAndTimers();
        postMessage("Ready");
    } else if (mode === "nested") {
        createCanvas2DAndTimers();
        nestedWorker = new Worker("destructor-order-worker.js");
        nestedWorker.addEventListener("message", (nestedEvent) => {
            if (nestedEvent.data === "Ready")
                postMessage("Ready");
        });
        nestedWorker.postMessage({mode: "webgl"});
    }
};
