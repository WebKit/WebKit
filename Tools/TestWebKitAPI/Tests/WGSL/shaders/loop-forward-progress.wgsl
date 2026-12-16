// The forward-progress check of for, while and loop statements (WGSLMetalCompilationTests.LoopForwardProgressWithShaderValidation).
@group(0) @binding(0) var<uniform> limit: u32;
@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> {
    return vec4<f32>(f32(i), 0.0, 0.0, 1.0);
}
@fragment fn fs() -> @location(0) vec4<f32> {
    var sum = 0u;
    for (var i = 0u; i < limit; i++) {
        sum += i;
    }
    var j = 0u;
    while (j < limit) {
        sum += j;
        j++;
    }
    var k = 0u;
    loop {
        if (k >= limit) {
            break;
        }
        sum += k;
        k++;
    }
    return vec4<f32>(f32(sum), 0.0, 0.0, 1.0);
}
