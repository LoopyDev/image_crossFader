#version 150
// Rect textures (pixel coords)
uniform sampler2DRect texLight;
uniform sampler2DRect texDark;

uniform float progress;     // 0..1 (amount of DARK)
uniform int   mode;         // 0=Crossfade, 1=Wipe L->R, 2=Wipe R->L
uniform vec2  resolution;   // window size in pixels
uniform float softness;     // fraction of width (0..~0.25). Edge half-width.

out vec4 outputColor;

void main(){
    // Flip Y so (0,0) = top-left like oF draw coords
    vec2 frag = vec2(gl_FragCoord.x, resolution.y - gl_FragCoord.y);

    // Normalize x for wipe math
    float u = frag.x / resolution.x;

    // At least one pixel of softness (prevents banding on tiny values)
    float s = max(softness, 1.0 / resolution.x);

    float weight = progress; // default crossfade

    if (mode == 1){
        // --- Wipe Left -> Right (DARK grows from the left)
        // Move the *center* of the soft band from off-screen (-s) to off-screen (+1+s)
        // so that at progress=0 the entire band is left of the screen -> no visible change.
        float edge = -s + progress * (1.0 + 2.0 * s);
        // Pixels LEFT of edge are DARK (with soft edge of width 2*s):
        weight = 1.0 - smoothstep(edge - s, edge + s, u);

    } else if (mode == 2){
        // --- Wipe Right -> Left (DARK grows from the right)
        // Start the band fully off the right side (1+s), sweep to left off-screen (-s)
        float edge = 1.0 + s - progress * (1.0 + 2.0 * s);
        // Pixels RIGHT of edge are DARK (with soft edge):
        weight = smoothstep(edge - s, edge + s, u);
    }

    vec4 cL = texture(texLight, frag);
    vec4 cD = texture(texDark,  frag);
    outputColor = mix(cL, cD, clamp(weight, 0.0, 1.0));
}
