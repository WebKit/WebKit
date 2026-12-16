// A packed vec3 read in a shared pointer initializer is unpacked once (fast/webgpu/shared-pointer-packed-vec3-unpack.html).
struct S {
    f0: array<vec3f, 1>,
}
@group(0) @binding(0) var<storage, read_write> buf: array<S>;

@compute @workgroup_size(1)
fn main() {
    let p = &buf[0].f0[u32(buf[0].f0[arrayLength(&buf) - 1].xy.x)];
    let a = *p;
    buf[0].f0[0] = a + *p;
}
