// Example custom ClassicMac fragment shader modifier (.frag)
// Load at runtime via: View -> Shader Modifiers... -> Load Custom .frag...
//
// Available standard uniforms:
//   sampler2D uTex        - 512x342 Classic Mac framebuffer texture
//   vec2      uMacSize    - vec2(512.0, 342.0)
//   vec2      uResolution - active GPU viewport pixel dimensions
//   float     uTime       - elapsed seconds
//   varying vec2 vUV      - texture coordinates [0..1]

#version 120
uniform sampler2D uTex;
uniform vec2 uMacSize;
uniform vec2 uResolution;
uniform float uTime;
varying vec2 vUV;

void main() {
    // Classic P1 Green CRT Terminal / Night Phosphor look with gentle scanlines
    vec3 src = texture2D(uTex, vUV).rgb;
    float lum = dot(src, vec3(0.299, 0.587, 0.114));
    float scan = 0.88 + 0.12 * sin(vUV.y * uMacSize.y * 6.2831853);
    vec3 greenPhosphor = vec3(lum * 0.18, lum * 1.05, lum * 0.36) * scan;
    gl_FragColor = vec4(clamp(greenPhosphor, 0.0, 1.0), 1.0);
}
