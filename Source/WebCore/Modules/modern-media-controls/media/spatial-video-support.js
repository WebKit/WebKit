/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

class SpatialVideoSupport extends MediaControllerSupport
{
    constructor(mediaController)
    {
        super(mediaController);
        this._active = false;
        this._yaw = 0;
        this._pitch = 0;
        this._dragging = false;
        this._moved = false;
        this._lastX = 0;
        this._lastY = 0;
        this._pinching = false;
        this._needsPanAnchor = false;
        this._activePointers = new Set;
        this._pinchStartFieldOfView = 0;
        this._projection = "equirect360";
        this._cameraFieldOfView = 0;
        this._maybeEnable();
    }

    get active()
    {
        return this._active;
    }

    get mediaEvents()
    {
        return ["loadedmetadata", "resize", "webkitprojectionchanged", "webkitcameraviewchanged"];
    }

    get tracksToMonitor()
    {
        const videoTracks = this.mediaController.media.videoTracks;
        return videoTracks ? [videoTracks] : [];
    }

    shouldBeEnabled(controlsAvailable)
    {
        if (controlsAvailable)
            return true;

        return this.mediaController.media.webkitPresentationMode !== "picture-in-picture";
    }

    enable()
    {
        const host = this.mediaController.host;
        if (!host || !host.spatialVideoRenderingEnabled)
            return;
        super.enable();
        if (this._active === false)
            this._maybeEnable();
    }

    handleEvent()
    {
        this._maybeEnable();
    }

    disable()
    {
        super.disable();
        this._teardown();
    }

    _maybeEnable()
    {
        const media = this.mediaController.media;
        if (!(media instanceof HTMLVideoElement))
            return;

        const host = this.mediaController.host;
        if (!host || !host.spatialVideoRenderingEnabled)
            return;

        const resolved = this._resolveProjection(media, host);

        if (resolved === undefined)
            return;

        if (!resolved) {
            if (this._active)
                this._teardown();
            return;
        }

        this._applyDeclaredCameraView(media);

        if (this._active) {
            if (resolved.projection === this._projection && resolved.fovDegrees === this._fovDegrees)
                return;
            this._projection = resolved.projection;
            this._fovDegrees = resolved.fovDegrees;
            this._buildMesh(this._projection);
            return;
        }

        this._projection = resolved.projection;
        this._fovDegrees = resolved.fovDegrees;

        if (!media.videoWidth || !media.videoHeight)
            return;

        this._enable();
    }

    _resolveProjection(media, host)
    {
        const keyword = media.getAttribute("projection")?.trim().toLowerCase();
        const declared = Object.hasOwn(ProjectionAttributeValues, keyword) ? ProjectionAttributeValues[keyword] : null;
        if (declared === PresentFlatMarker)
            return null;
        if (declared)
            return { projection: declared, fovDegrees: null };

        const fov = typeof host.spatialVideoHorizontalFieldOfView === "number" ? host.spatialVideoHorizontalFieldOfView / SpatialVideoSupport.FieldOfViewScale : null;
        const kind = host.spatialVideoProjectionKind;
        const resolved = projectionForKind(kind, fov);
        if (resolved) {
            this._resolvedResource = media.currentSrc;
            return resolved;
        }

        if (!kind && this._resolvedResource === media.currentSrc)
            return undefined;

        this._resolvedResource = null;
        return null;
    }

    _applyDeclaredCameraView(media)
    {
        this._cameraFieldOfView = clampFieldOfView(media.defaultFieldOfView);
        this._yaw = media.defaultYaw * Math.PI / 180;
        this._pitch = clampPitch(media.defaultPitch * Math.PI / 180);
        this._yawInDegrees = degreesAsGiven(media.defaultYaw, this._yaw);
        this._pitchInDegrees = degreesAsGiven(media.defaultPitch, this._pitch);
        this._reportedCamera = { yaw: media.defaultYaw, pitch: media.defaultPitch, fieldOfView: media.defaultFieldOfView };
    }

    // The element holds whatever was last reported to it, so a live value that differs from that is
    // one a page assigned, and the renderer adopts it.
    _adoptScriptedCameraView()
    {
        const media = this.mediaController.media;
        const reported = this._reportedCamera;
        if (!media || !reported || typeof media.yaw !== "number")
            return;

        if (media.yaw !== reported.yaw) {
            this._yaw = media.yaw * Math.PI / 180;
            this._yawInDegrees = degreesAsGiven(media.yaw, this._yaw);
        }
        if (media.pitch !== reported.pitch) {
            this._pitch = clampPitch(media.pitch * Math.PI / 180);
            this._pitchInDegrees = degreesAsGiven(media.pitch, this._pitch);
        }
        if (media.fieldOfView !== reported.fieldOfView)
            this._cameraFieldOfView = clampFieldOfView(media.fieldOfView);
    }

    _enable()
    {
        const shadowRoot = this.mediaController.shadowRoot;
        if (!shadowRoot)
            return;

        const canvas = document.createElement("canvas");
        canvas.style.position = "absolute";
        canvas.style.top = "0";
        canvas.style.left = "0";
        canvas.style.width = "100%";
        canvas.style.height = "100%";
        canvas.style.zIndex = "0";
        canvas.style.visibility = "visible";
        canvas.style.touchAction = "none";
        this.mediaController.container.insertBefore(canvas, this.mediaController.container.firstChild);
        this._canvas = canvas;

        const gl = canvas.getContext("webgl2", { antialias: true, alpha: false });
        if (!gl) {
            canvas.remove();
            this._canvas = null;
            return;
        }
        this._gl = gl;

        if (!this._initGL()) {
            canvas.remove();
            this._canvas = null;
            return;
        }

        this._installInteraction(canvas);
        this._active = true;
        this._reportRendererActive(true);
        this._resize();
        this._startRenderLoops();
    }

    _initGL()
    {
        const gl = this._gl;
        const vertexShader = `
            attribute vec3 aPosition;
            attribute vec2 aTexCoord;
            attribute float aEdgeDistance;
            uniform mat4 uModelViewProjection;
            varying vec2 vTexCoord;
            varying float vEdgeDistance;
            void main() {
                vTexCoord = aTexCoord;
                vEdgeDistance = aEdgeDistance;
                gl_Position = uModelViewProjection * vec4(aPosition, 1.0);
            }`;
        const fragmentShader = `
            precision mediump float;
            varying vec2 vTexCoord;
            varying float vEdgeDistance;
            uniform sampler2D uTexture;
            uniform float uFeather;
            void main() {
                vec4 color = texture2D(uTexture, vTexCoord);
                if (uFeather > 0.0)
                    color.rgb *= 1.0 - smoothstep(1.0 - uFeather, 1.0, vEdgeDistance);
                gl_FragColor = color;
            }`;

        const program = this._link(vertexShader, fragmentShader);
        if (!program)
            return false;
        this._program = program;
        gl.useProgram(program);
        this._positionLocation = gl.getAttribLocation(program, "aPosition");
        this._texCoordLocation = gl.getAttribLocation(program, "aTexCoord");
        this._edgeDistanceLocation = gl.getAttribLocation(program, "aEdgeDistance");
        this._mvpLocation = gl.getUniformLocation(program, "uModelViewProjection");
        this._featherLocation = gl.getUniformLocation(program, "uFeather");

        this._buildMesh(this._projection);

        this._texture = gl.createTexture();
        gl.bindTexture(gl.TEXTURE_2D, this._texture);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
        const anisoExtension = gl.getExtension("EXT_texture_filter_anisotropic");
        if (anisoExtension) {
            const maxAniso = gl.getParameter(anisoExtension.MAX_TEXTURE_MAX_ANISOTROPY_EXT);
            gl.texParameterf(gl.TEXTURE_2D, anisoExtension.TEXTURE_MAX_ANISOTROPY_EXT, Math.min(8, maxAniso));
        }
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([0, 0, 0, 255]));
        this._applyMipmapLimit();
        return true;
    }

    _link(vertexSource, fragmentSource)
    {
        const gl = this._gl;
        const compile = (type, source) => {
            const shader = gl.createShader(type);
            gl.shaderSource(shader, source);
            gl.compileShader(shader);
            if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
                gl.deleteShader(shader);
                return null;
            }
            return shader;
        };
        const vertexShader = compile(gl.VERTEX_SHADER, vertexSource);
        const fragmentShader = compile(gl.FRAGMENT_SHADER, fragmentSource);
        if (!vertexShader || !fragmentShader)
            return null;
        const program = gl.createProgram();
        gl.attachShader(program, vertexShader);
        gl.attachShader(program, fragmentShader);
        gl.linkProgram(program);
        if (!gl.getProgramParameter(program, gl.LINK_STATUS))
            return null;
        return program;
    }

    _buildMesh(projection)
    {
        const fov = this._fovDegrees;
        let geometry;
        if (projection === "fisheye") {
            geometry = this._makeFisheye(fov || 180);
            this._feather = SpatialVideoSupport.FeatherFraction;
        } else if (projection === "wideFOV") {
            geometry = this._makeFisheye(fov || 150);
            this._feather = SpatialVideoSupport.FeatherFraction;
        } else if (projection === "equirect180") {
            geometry = this._makeSphere(Math.PI);
            this._feather = SpatialVideoSupport.FeatherFraction;
        } else if (projection === "equiAngularCubemap") {
            geometry = this._makeEquiAngularCubemap();
            this._feather = 0;
        } else {
            geometry = this._makeSphere(2 * Math.PI);
            this._feather = 0;
        }
        this._mesh = this._uploadMesh(geometry);
        this._applyMipmapLimit();
    }

    _applyMipmapLimit()
    {
        const gl = this._gl;
        if (!this._texture)
            return;
        gl.bindTexture(gl.TEXTURE_2D, this._texture);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAX_LEVEL, this._maximumMipmapLevel());
    }

    _maximumMipmapLevel()
    {
        if (this._projection !== "equiAngularCubemap")
            return SpatialVideoSupport.UnlimitedMipmapLevel;
        const media = this.mediaController.media;
        const face = Math.min(media.videoWidth / SpatialVideoSupport.CubemapColumns, media.videoHeight / SpatialVideoSupport.CubemapRows);
        if (!face)
            return SpatialVideoSupport.UnlimitedMipmapLevel;
        return Math.max(0, Math.floor(Math.log2(Math.max(1, face / SpatialVideoSupport.MinimumCubemapFaceTexels))));
    }

    _makeEquiAngularCubemap(radius = 10)
    {
        const segments = 48, positions = [], texCoords = [], edges = [], indices = [];
        const media = this.mediaController.media;
        const tileWidth = 1 / SpatialVideoSupport.CubemapColumns, tileHeight = 1 / SpatialVideoSupport.CubemapRows;
        const insetU = media.videoWidth ? 0.5 / media.videoWidth : 0;
        const insetV = media.videoHeight ? 0.5 / media.videoHeight : 0;
        for (const face of EquiAngularCubemapFaces) {
            const base = positions.length / 3;
            const minU = face.column * tileWidth + insetU, maxU = (face.column + 1) * tileWidth - insetU;
            const minV = face.row * tileHeight + insetV, maxV = (face.row + 1) * tileHeight - insetV;
            for (let i = 0; i <= segments; i++) {
                const t = -1 + 2 * i / segments;
                for (let j = 0; j <= segments; j++) {
                    const s = -1 + 2 * j / segments;
                    const direction = equiAngularCubemapDirection(face.axis, Math.tan(s * Math.PI / 4), Math.tan(t * Math.PI / 4));
                    const length = Math.hypot(direction[0], direction[1], direction[2]);
                    positions.push(radius * direction[0] / length, radius * direction[1] / length, radius * direction[2] / length);
                    const [localU, localV] = rotateUnitSquare((s + 1) / 2, (1 - t) / 2, face.rotation);
                    texCoords.push(minU + localU * (maxU - minU), minV + localV * (maxV - minV));
                    edges.push(0);
                }
            }
            const cols = segments + 1;
            for (let i = 0; i < segments; i++) {
                for (let j = 0; j < segments; j++) {
                    const topLeft = base + i * cols + j, bottomLeft = topLeft + cols;
                    indices.push(topLeft, topLeft + 1, bottomLeft, topLeft + 1, bottomLeft + 1, bottomLeft);
                }
            }
        }
        return { positions, texCoords, edges, indices };
    }

    _makeSphere(span, radius = 10)
    {
        const stacks = 48, slices = 96, positions = [], texCoords = [], edges = [], indices = [];
        const lonStart = -span / 2;
        const hasBoundary = span < 2 * Math.PI - 0.001;
        for (let i = 0; i <= stacks; i++) {
            const v = i / stacks, lat = Math.PI / 2 - v * Math.PI;
            for (let j = 0; j <= slices; j++) {
                const u = j / slices, lon = lonStart + u * span;
                positions.push(radius * Math.cos(lat) * Math.sin(lon), radius * Math.sin(lat), -radius * Math.cos(lat) * Math.cos(lon));
                texCoords.push(u, v);
                edges.push(hasBoundary ? 1.0 - 2.0 * Math.min(u, 1.0 - u) : 0.0);
            }
        }
        const cols = slices + 1;
        for (let i = 0; i < stacks; i++) {
            for (let j = 0; j < slices; j++) {
                const topLeft = i * cols + j, bottomLeft = topLeft + cols;
                indices.push(topLeft, topLeft + 1, bottomLeft, topLeft + 1, bottomLeft + 1, bottomLeft);
            }
        }
        return { positions, texCoords, edges, indices };
    }

    _makeFisheye(fovDegrees, radius = 10)
    {
        const rings = 48, segments = 96, positions = [], texCoords = [], edges = [], indices = [];
        const fovHalf = (fovDegrees / 2) * Math.PI / 180;
        for (let i = 0; i <= rings; i++) {
            const t = i / rings, theta = t * fovHalf;
            for (let j = 0; j <= segments; j++) {
                const phi = j / segments * 2 * Math.PI;
                positions.push(radius * Math.sin(theta) * Math.cos(phi), radius * Math.sin(theta) * Math.sin(phi), -radius * Math.cos(theta));
                const uvRadius = 0.5 * t;
                texCoords.push(0.5 + uvRadius * Math.cos(phi), 0.5 - uvRadius * Math.sin(phi));
                edges.push(t);
            }
        }
        const cols = segments + 1;
        for (let i = 0; i < rings; i++) {
            for (let j = 0; j < segments; j++) {
                const topLeft = i * cols + j, bottomLeft = topLeft + cols;
                indices.push(topLeft, topLeft + 1, bottomLeft, topLeft + 1, bottomLeft + 1, bottomLeft);
            }
        }
        return { positions, texCoords, edges, indices };
    }

    _uploadMesh({ positions, texCoords, edges, indices })
    {
        const gl = this._gl;
        const position = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, position);
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(positions), gl.STATIC_DRAW);
        const texCoord = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, texCoord);
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(texCoords), gl.STATIC_DRAW);
        const edge = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, edge);
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(edges), gl.STATIC_DRAW);
        const index = gl.createBuffer();
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, index);
        gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint16Array(indices), gl.STATIC_DRAW);
        return { position, texCoord, edge, index, count: indices.length };
    }

    _installInteraction(canvas)
    {
        const container = this.mediaController.container;
        this._savedContainerTouchAction = container.style.touchAction;
        container.style.touchAction = "none";

        const isCameraSurface = (target) => target === canvas || target === container || target === this.mediaController.controls?.element;

        this._onPointerDown = (event) => {
            if (!isCameraSurface(event.target))
                return;
            try {
                event.target.setPointerCapture(event.pointerId);
            } catch { }
            this._activePointers.add(event.pointerId);
            if (this._pinching)
                return;
            // This already anchors the drag, so a pending re-anchor would only throw the first
            // move away.
            this._needsPanAnchor = false;
            this._dragging = true;
            this._moved = false;
            this._lastX = event.clientX;
            this._lastY = event.clientY;
        };
        this._onPointerMove = (event) => {
            if (this._pinching)
                return;
            if (this._needsPanAnchor) {
                if (!this._activePointers.has(event.pointerId))
                    return;
                this._needsPanAnchor = false;
                // A finger left over from the pinch can pan from here, but only once it is the
                // only one down: the pinch cleared _dragging and its pointer never went up.
                this._dragging = this._activePointers.size === 1;
                this._lastX = event.clientX;
                this._lastY = event.clientY;
                return;
            }
            if (!this._dragging)
                return;
            const dx = event.clientX - this._lastX, dy = event.clientY - this._lastY;
            if (!this._moved && Math.abs(dx) + Math.abs(dy) < SpatialVideoSupport.DragTolerance)
                return;
            this._moved = true;
            event.preventDefault();
            event.stopPropagation();
            this._yaw -= dx * SpatialVideoSupport.DragSpeed;
            this._pitch -= dy * SpatialVideoSupport.DragSpeed;
            this._pitch = clampPitch(this._pitch);
            this._lastX = event.clientX;
            this._lastY = event.clientY;
        };
        this._onPointerUp = (event) => {
            if (!this._activePointers.delete(event.pointerId))
                return;
            if (this._moved) {
                event.preventDefault();
                event.stopPropagation();
            }
            this._dragging = false;
        };
        this._onClick = (event) => {
            if (!isCameraSurface(event.target))
                return;
            if (this._moved) {
                event.preventDefault();
                event.stopPropagation();
                this._moved = false;
            }
        };
        this._onWheel = (event) => {
            if (!isCameraSurface(event.target))
                return;
            event.preventDefault();
            event.stopPropagation();
            this._cameraFieldOfView = clampFieldOfView(this._cameraFieldOfView + event.deltaY * SpatialVideoSupport.ZoomSpeed);
        };
        container.addEventListener("pointerdown", this._onPointerDown, true);
        container.addEventListener("pointermove", this._onPointerMove, true);
        container.addEventListener("pointerup", this._onPointerUp, true);
        container.addEventListener("pointercancel", this._onPointerUp, true);
        container.addEventListener("click", this._onClick, true);
        container.addEventListener("wheel", this._onWheel, true);

        this._pinchGestureRecognizer = new PinchGestureRecognizer(container, this);
        this._pinchGestureRecognizer.scaleThreshold = SpatialVideoSupport.PinchScaleThreshold;
    }

    gestureRecognizerStateDidChange(recognizer)
    {
        if (recognizer !== this._pinchGestureRecognizer)
            return;

        switch (recognizer.state) {
        case GestureRecognizer.States.Began:
            this._pinching = true;
            this._dragging = false;
            this._pinchStartFieldOfView = this._cameraFieldOfView;
            break;
        case GestureRecognizer.States.Changed:
            this._cameraFieldOfView = clampFieldOfView(this._pinchStartFieldOfView / recognizer.scale);
            break;
        case GestureRecognizer.States.Ended:
        case GestureRecognizer.States.Cancelled:
        case GestureRecognizer.States.Failed:
            if (this._pinching) {
                this._pinching = false;
                this._needsPanAnchor = true;
            }
            break;
        }
    }

    _removeInteraction()
    {
        const container = this.mediaController.container;
        if (!container || !this._onPointerDown)
            return;
        container.removeEventListener("pointerdown", this._onPointerDown, true);
        container.removeEventListener("pointermove", this._onPointerMove, true);
        container.removeEventListener("pointerup", this._onPointerUp, true);
        container.removeEventListener("pointercancel", this._onPointerUp, true);
        container.removeEventListener("click", this._onClick, true);
        container.removeEventListener("wheel", this._onWheel, true);
        if (this._pinchGestureRecognizer) {
            this._pinchGestureRecognizer.enabled = false;
            this._pinchGestureRecognizer = null;
        }
        this._dragging = false;
        this._pinching = false;
        this._needsPanAnchor = false;
        this._activePointers.clear();
        if (this._savedContainerTouchAction !== undefined)
            container.style.touchAction = this._savedContainerTouchAction;
    }

    _desiredCanvasSize()
    {
        const canvas = this._canvas;
        const dpr = Math.min(window.devicePixelRatio || 1, 2);
        const host = this.mediaController.host;

        let width = canvas.clientWidth;
        let height = canvas.clientHeight;
        if (host && host.projectionViewportWidth > 0 && host.projectionViewportHeight > 0) {
            width = host.projectionViewportWidth;
            height = host.projectionViewportHeight;
        }

        return [Math.max(1, Math.floor(width * dpr)), Math.max(1, Math.floor(height * dpr))];
    }

    _canvasSizeChanged()
    {
        const [width, height] = this._desiredCanvasSize();
        return this._canvas.width !== width || this._canvas.height !== height;
    }

    _resize()
    {
        const [width, height] = this._desiredCanvasSize();
        this._canvas.width = width;
        this._canvas.height = height;
    }

    _startRenderLoops()
    {
        const media = this.mediaController.media;
        this._useVideoFrameCallback = typeof media.requestVideoFrameCallback === "function";
        if (!this._uploadFrame())
            return;
        if (this._useVideoFrameCallback)
            this._videoFrameCallback = media.requestVideoFrameCallback(() => this._onVideoFrame());
        this._animationFrame = requestAnimationFrame(() => this._drawLoop());
    }

    _onVideoFrame()
    {
        if (!this._active)
            return;
        this._uploadFrame();
        this._videoFrameCallback = this.mediaController.media.requestVideoFrameCallback(() => this._onVideoFrame());
    }

    _uploadFrame()
    {
        const gl = this._gl, media = this.mediaController.media;
        if (media.readyState < media.HAVE_CURRENT_DATA)
            return true;
        gl.bindTexture(gl.TEXTURE_2D, this._texture);
        try {
            gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, media);
        } catch {
            this._teardown();
            return false;
        }
        gl.generateMipmap(gl.TEXTURE_2D);
        return true;
    }

    _drawLoop()
    {
        if (!this._active)
            return;

        this._adoptScriptedCameraView();

        const gl = this._gl;

        if (!this._useVideoFrameCallback && !this._uploadFrame())
            return;

        if (this._canvasSizeChanged())
            this._resize();

        gl.viewport(0, 0, this._canvas.width, this._canvas.height);
        gl.clearColor(0, 0, 0, 1);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
        gl.enable(gl.DEPTH_TEST);

        const projection = perspective(this._cameraFieldOfView, this._canvas.width / this._canvas.height, 0.05, 100);
        const view = mul4(rotX(this._pitch), rotY(this._yaw));
        gl.uniformMatrix4fv(this._mvpLocation, false, new Float32Array(mul4(projection, view)));
        gl.uniform1f(this._featherLocation, this._feather);

        const mesh = this._mesh;
        gl.bindBuffer(gl.ARRAY_BUFFER, mesh.position);
        gl.enableVertexAttribArray(this._positionLocation);
        gl.vertexAttribPointer(this._positionLocation, 3, gl.FLOAT, false, 0, 0);
        gl.bindBuffer(gl.ARRAY_BUFFER, mesh.texCoord);
        gl.enableVertexAttribArray(this._texCoordLocation);
        gl.vertexAttribPointer(this._texCoordLocation, 2, gl.FLOAT, false, 0, 0);
        if (this._edgeDistanceLocation >= 0) {
            gl.bindBuffer(gl.ARRAY_BUFFER, mesh.edge);
            gl.enableVertexAttribArray(this._edgeDistanceLocation);
            gl.vertexAttribPointer(this._edgeDistanceLocation, 1, gl.FLOAT, false, 0, 0);
        }
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, mesh.index);
        gl.drawElements(gl.TRIANGLES, mesh.count, gl.UNSIGNED_SHORT, 0);

        this._reportCamera();
        this._reportRenderedFrame();

        this._animationFrame = requestAnimationFrame(() => this._drawLoop());
    }

    _reportRenderedFrame()
    {
        const host = this.mediaController.host;
        if (!host || typeof host.projectionFrameDidRender !== "function" || !this._canvas)
            return;
        host.projectionFrameDidRender(this._canvas);
    }

    _reportCamera()
    {
        const host = this.mediaController.host;
        if (!host || typeof host.spatialCameraDidMove !== "function")
            return;
        const camera = {
            yaw: degreesFor(this._yawInDegrees, this._yaw),
            pitch: degreesFor(this._pitchInDegrees, this._pitch),
            fieldOfView: this._cameraFieldOfView,
        };
        this._reportedCamera = camera;
        host.spatialCameraDidMove(camera.yaw, camera.pitch, camera.fieldOfView);
    }

    _reportRendererActive(active)
    {
        const host = this.mediaController.host;
        if (!host || typeof host.setSpatialVideoRendererActive !== "function")
            return;
        host.setSpatialVideoRendererActive(active);
    }

    _teardown()
    {
        this._active = false;
        this._reportRendererActive(false);
        const host = this.mediaController.host;
        if (host && typeof host.projectionRendererDidStop === "function")
            host.projectionRendererDidStop();
        if (this._animationFrame)
            cancelAnimationFrame(this._animationFrame);
        const media = this.mediaController.media;
        if (this._videoFrameCallback && typeof media.cancelVideoFrameCallback === "function")
            media.cancelVideoFrameCallback(this._videoFrameCallback);
        this._removeInteraction();
        if (this._canvas) {
            this._canvas.remove();
            this._canvas = null;
        }
        this._gl = null;
        this._program = null;
        this._texture = null;
        this._mesh = null;
        this._mvpLocation = null;
        this._featherLocation = null;
        if (media)
            media.style.visibility = "";
    }
}

SpatialVideoSupport.FeatherFraction = 0.12;
SpatialVideoSupport.FieldOfViewScale = 1000;
SpatialVideoSupport.MinimumCameraFieldOfView = 30;
SpatialVideoSupport.MaximumCameraFieldOfView = 110;
SpatialVideoSupport.DragTolerance = 3;
SpatialVideoSupport.PinchScaleThreshold = 0.02;
SpatialVideoSupport.DragSpeed = 0.005;
SpatialVideoSupport.ZoomSpeed = 0.1;
SpatialVideoSupport.CubemapColumns = 3;
SpatialVideoSupport.CubemapRows = 2;
SpatialVideoSupport.MinimumCubemapFaceTexels = 8;
SpatialVideoSupport.UnlimitedMipmapLevel = 1000;
const PresentFlatMarker = "rectilinear";
const ProjectionAttributeValues = {
    "auto": null,
    "rectilinear": PresentFlatMarker,
    "equirectangular": "equirect360",
    "half-equirectangular": "equirect180",
    "fisheye": "fisheye",
    "parametric": "wideFOV",
    "equiangular-cubemap": "equiAngularCubemap",
};

function projectionForKind(kind, fovDegrees)
{
    switch (kind) {
    case "Equirectangular":
        return { projection: "equirect360", fovDegrees: null };
    case "HalfEquirectangular":
        return { projection: "equirect180", fovDegrees: null };
    case "Parametric":
    case "AppleImmersiveVideo":
        return { projection: "wideFOV", fovDegrees };
    }
    return null;
}

const EquiAngularCubemapFaces = [
    { axis: "left", column: 0, row: 0, rotation: 0 },
    { axis: "front", column: 1, row: 0, rotation: 0 },
    { axis: "right", column: 2, row: 0, rotation: 0 },
    { axis: "down", column: 0, row: 1, rotation: 1 },
    { axis: "back", column: 1, row: 1, rotation: 3 },
    { axis: "up", column: 2, row: 1, rotation: 1 },
];

function equiAngularCubemapDirection(axis, u, v)
{
    switch (axis) {
    case "front":
        return [u, v, -1];
    case "back":
        return [-u, v, 1];
    case "left":
        return [-1, v, -u];
    case "right":
        return [1, v, u];
    case "up":
        return [u, 1, v];
    case "down":
        return [u, -1, -v];
    }
    return [u, v, -1];
}

function rotateUnitSquare(u, v, rotation)
{
    switch (rotation & 3) {
    case 1:
        return [v, 1 - u];
    case 2:
        return [1 - u, 1 - v];
    case 3:
        return [1 - v, u];
    }
    return [u, v];
}

function clampFieldOfView(degrees)
{
    return Math.max(SpatialVideoSupport.MinimumCameraFieldOfView, Math.min(SpatialVideoSupport.MaximumCameraFieldOfView, degrees));
}

function clampPitch(radians)
{
    const limit = Math.PI / 2 - 0.01;
    return Math.max(-limit, Math.min(limit, radians));
}

function degreesAsGiven(degrees, radians)
{
    return degrees * Math.PI / 180 === radians ? { degrees, radians } : null;
}

function degreesFor(given, radians)
{
    return given && given.radians === radians ? given.degrees : radians * 180 / Math.PI;
}

function perspective(fovDegrees, aspect, near, far)
{
    const f = 1 / Math.tan(fovDegrees * Math.PI / 360), nf = 1 / (near - far);
    return [f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) * nf, -1, 0, 0, 2 * far * near * nf, 0];
}

function mul4(a, b)
{
    const o = new Array(16);
    for (let r = 0; r < 4; r++) {
        for (let c = 0; c < 4; c++)
            o[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] + a[12 + r] * b[c * 4 + 3];
    }
    return o;
}

function rotY(a) { const c = Math.cos(a), s = Math.sin(a); return [c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, 0, 0, 0, 1]; }
function rotX(a) { const c = Math.cos(a), s = Math.sin(a); return [1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, 0, 0, 0, 1]; }
