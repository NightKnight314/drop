// The shader for Windows and Linux: drop.metal in GLSL, kept line for line so a change to one is easy
// to make in the other. `GLSL` turns the code into a string; the compiler drops the comments.
#define GLSL(...) "#version 330 core\n" #__VA_ARGS__

#define LOOK                                                  \
    layout(std140) uniform Look {                             \
        float window, scale, size, surface;                   \
        float blob, blobShare, broad, broadShare;             \
        vec2 middle, face;                                    \
        vec2 shape; float lean, blink;                        \
        vec2 gaze; float joy, surprise;                       \
        float faceOn, faceSize, glass, lift;                  \
        float hue, saturation, brightness, opacity;           \
        float shine, depth, shadow, tap;                      \
        vec2 ripple; float rippleAge, unused;                 \
    } u;
#define WRAP(...) GLSL(__VA_ARGS__)

static const char kBlobVertex[] = WRAP(LOOK
layout(location = 0) in vec2 dot_;
out vec2 q;
flat out vec2 share;
void main() {
    q = vec2((gl_VertexID & 1) != 0 ? 1.0 : -1.0, (gl_VertexID & 2) != 0 ? 1.0 : -1.0);
    bool broad = (gl_InstanceID & 1) != 0;
    share = broad ? vec2(0.0, u.broadShare) : vec2(u.blobShare, 0.0);
    gl_Position = vec4((dot_ + q * (broad ? u.broad : u.blob)) / u.window * 2.0 - 1.0, 0.0, 1.0);
}
);

static const char kBlobFragment[] = GLSL(
in vec2 q;
flat in vec2 share;
out vec2 total;
void main() {
    float w = max(1.0 - dot(q, q), 0.0);
    total = share * w * w;
}
);

static const char kDropVertex[] = GLSL(
void main() {
    gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
);

static const char kDropFragment[] = WRAP(LOOK
uniform sampler2D t;
out vec4 color;
const vec2 LIGHT = vec2(-0.61, 0.79);  // the lamp sits up and to the left

float sat(float x) { return clamp(x, 0.0, 1.0); }
vec3 sat(vec3 x) { return clamp(x, 0.0, 1.0); }

// Bicubic, because a bilinear field would show its texels as facets in the highlights.
vec2 field(vec2 p) {
    vec2 size = vec2(textureSize(t, 0));
    vec2 x = p / u.window * size - 0.5;
    vec2 f = fract(x), b = floor(x), g = 1.0 - f;
    vec2 w0 = g * g * g / 6.0, w1 = 2.0 / 3.0 - f * f * (2.0 - f) * 0.5;
    vec2 w3 = f * f * f / 6.0, w2 = 1.0 - w0 - w1 - w3;
    vec2 a = w0 + w1, c = w2 + w3;
    vec2 lo = (b - 0.5 + w1 / a) / size, hi = (b + 1.5 + w3 / c) / size;
    return a.y * (a.x * texture(t, lo).rg + c.x * texture(t, vec2(hi.x, lo.y)).rg)
         + c.y * (a.x * texture(t, vec2(lo.x, hi.y)).rg + c.x * texture(t, hi).rg);
}

// Height in points: a rounded lip at the edge, plus a dome where there is liquid all around.
float rise(vec2 f) {
    float lip = sqrt(max(1.0 - exp(-max(f.x - u.surface, 0.0) * 5.0), 0.0));
    float dome = smoothstep(0.1, 1.05, f.y);
    return u.depth * lip * (0.75 * u.blob + 0.75 * u.size * dome);
}

vec2 turn(vec2 p, float a) {
    float c = cos(a), s = sin(a);
    return vec2(c * p.x + s * p.y, c * p.y - s * p.x);
}

float box(vec2 p, vec2 half_, float r) {
    vec2 q = abs(p) - half_ + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

vec3 paint(vec3 under, vec3 ink, float d, float soft, float amount) {
    return mix(under, ink, amount * (1.0 - smoothstep(-soft, soft, d)));
}

vec3 dye() {
    vec3 k = sat(abs(fract(u.hue + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0);
    return u.brightness * mix(vec3(1), k, u.saturation);
}

// `p` is in body radii from the face's middle.
vec3 face(vec3 c, vec3 base, vec2 p, float px) {
    vec3 ink = base * 0.14;
    p = turn(p, u.lean) / u.faceSize;
    px /= u.faceSize;
    p = p - u.gaze * vec2(0.13, 0.10) - vec2(0, 0.03);
    float glad = smoothstep(0.05, 0.3, u.joy) * (1.0 - u.surprise);
    vec2 m = vec2(abs(p.x), p.y);

    vec2 cheek = (m - vec2(0.53, -0.15)) / vec2(0.15, 0.095);
    vec3 blush = mix(base, vec3(1.0, 0.75, 0.75), 0.55);
    c = mix(c, blush, 0.6 * (0.7 + 0.3 * glad) * (1.0 - smoothstep(0.2, 1.1, length(cheek))));

    vec2 e = m - vec2(0.31, 0.04);
    float open = max(1.0 - u.blink, 0.09);
    vec2 er = vec2(0.112, 0.158 * open) * (1.0 + 0.16 * u.surprise);
    c = paint(c, ink, (length(e / er) - 1.0) * min(er.x, er.y), px, 1.0 - glad);
    vec2 g = vec2(p.x - sign(p.x) * 0.31, p.y - 0.04) - u.gaze * 0.022;
    float shine = (1.0 - glad) * smoothstep(0.5, 0.9, open);
    c = paint(c, vec3(1), length(g - vec2(-0.034, 0.062)) - 0.042, px, shine);
    c = paint(c, mix(base, vec3(1), 0.75), length(g - vec2(0.038, -0.06)) - 0.021, px, shine * 0.8);

    vec2 a = e + vec2(0, 0.06);
    float arc = a.y > 0.0 ? abs(length(a) - 0.115) : length(vec2(abs(a.x) - 0.115, a.y));
    c = paint(c, ink, arc - 0.031, px, glad);

    vec2 s = p - vec2(0, -0.17);
    float smile = s.y < 0.0 ? abs(length(s) - 0.095) : length(vec2(abs(s.x) - 0.095, s.y));
    c = paint(c, ink, smile - 0.024, px, (1.0 - glad) * (1.0 - u.surprise));
    float grin = max(length(s) - 0.15, s.y);
    c = paint(c, ink, grin - 0.015, px, glad);
    c = paint(c, vec3(1.0, 0.45, 0.45), max(length(s - vec2(0, -0.14)) - 0.085, grin + 0.012), px, glad);
    vec2 o = (p - vec2(0, -0.24)) / vec2(0.066, 0.088);
    return paint(c, ink, (length(o) - 1.0) * 0.066, px, u.surprise);
}

// Light and shade on the glass itself. Premultiplied, so light can add without covering.
vec4 throwShade(vec2 p, vec2 here, vec3 base) {
    vec2 off = -LIGHT * u.size * (0.12 + 0.42 * u.lift);
    vec2 there = field(p - off);
    float soft = smoothstep(0.12, mix(0.75, 1.1, u.lift), there.y);
    float tight = smoothstep(0.0, u.surface * 1.6, there.x) * (1.0 - u.lift) * 0.3;
    float contact = smoothstep(0.0, u.surface, here.x) * 0.2;
    float dark = u.shadow * (mix(0.42, 0.34, u.lift) * soft + tight + contact);
    // The body acts as a lens and gathers its own colour on the side away from the lamp.
    vec2 q = turn((p - u.face - off) / (u.size * u.shape) + LIGHT * 1.12, atan(-LIGHT.y, -LIGHT.x));
    float spot = exp(-(q.x * q.x / 0.05 + q.y * q.y / 0.17)) * mix(0.6, 0.35, u.lift) * u.shadow;
    dark = min(dark, 0.65) * (1.0 - 0.5 * sat(spot));
    return vec4(base * 0.08 * dark + sat(base * 1.25 + 0.08) * spot * 0.6, dark + spot * 0.3);
}

void main() {
    // Rows come out top first, the way both systems' windows want them.
    vec2 p = vec2(gl_FragCoord.x, u.window * u.scale - gl_FragCoord.y) / u.scale;
    vec2 f = field(p);
    vec3 base = dye();
    vec2 rim = min(p, u.window - p);
    vec4 c = throwShade(p, f, base) * smoothstep(0.0, 30.0, min(rim.x, rim.y));

    const float reach = 2.0;
    vec2 h = vec2(reach, 0.0);
    vec2 r = field(p + h), l = field(p - h), a = field(p + h.yx), b = field(p - h.yx);
    float steep = max(length(vec2(r.x - l.x, a.x - b.x)) / (2.0 * reach), 1e-4);
    float cover = sat((f.x - u.surface) / steep * u.scale + 0.5);
    if (cover > 0.0) {
        float high = rise(f);
        vec3 n = normalize(vec3(rise(l) - rise(r), rise(b) - rise(a), 2.0 * reach));

        // Capillary ripples: a ring packet running out from where it was touched.
        vec2 away = (p - u.middle - u.ripple) / u.size;
        float far = length(away), front = far - u.rippleAge * 3.4;
        float swell = min(u.tap, 1.5) * exp(-u.rippleAge * 3.2) * exp(-front * front * 9.0) * sin(front * 19.0);
        vec2 tilt = far > 1e-3 ? away / far * swell * 0.5 : vec2(0.0);
        n = normalize(n + vec3(tilt, 0));

        float up = sat(n.z), lit = dot(n.xy, LIGHT);
        float thick = sat(high / (1.3 * u.size * max(u.depth, 0.3)));

        // The dye absorbs more with depth, and glows where the lamp's light leaves the far side.
        vec3 thin = sat(base * 1.2 + 0.07);
        vec3 d = mix(thin, base * 0.93, smoothstep(0.0, 0.7, thick));
        d *= 1.0 - 0.5 * smoothstep(0.1, 1.0, lit);
        d += (base * 0.55 + 0.1) * smoothstep(0.2, 0.92, -lit) * (0.35 + 0.65 * up);
        d *= mix(0.62, 1.0, smoothstep(0.0, 0.42, up));

        float marks = 0.0;
        if (u.faceOn > 0.5) {
            vec2 q = (p - u.face) / (u.size * u.shape) + tilt * 0.07;
            vec3 with = face(d, base, q, 0.8 / (u.size * u.scale) * 1.4);
            marks = sat(length(with - d) * 3.0);
            d = with;
        }

        // Reflections: a soft window, its small companion, and the room along the rim.
        vec2 w = turn(n.xy - LIGHT * 0.64, 0.66);
        float pane = 1.0 - smoothstep(-0.035, 0.035, box(w, vec2(0.21, 0.085), 0.06));
        float dot_ = 1.0 - smoothstep(0.03, 0.075, length(n.xy - vec2(-0.72, 0.22)));
        float edge = pow(1.0 - up, 3.0);
        vec3 tint = mix(vec3(1), base, 0.25);
        vec3 glare = u.shine * (vec3(1, 0.98, 0.97) * (pane * (0.78 + 0.2 * w.y / 0.085) + dot_ * 0.6)
                     + tint * (edge * (0.14 + 0.34 * smoothstep(0.3, 1.0, -lit)) + 0.10 * smoothstep(-0.2, 1.0, lit) * up));
        glare = sat(glare);

        // Thin liquid shows more of what is behind it; ink and reflections do not.
        float solid = u.opacity * mix(0.72, 1.0, smoothstep(0.05, 0.6, thick));
        solid = max(solid, marks * 0.95);
        // Glass behind the liquid replaces the cast shadow there, so let it be seen.
        if (u.glass > 0.5) c *= 0.25;
        vec3 body = sat(d) * solid;
        vec4 liquid = vec4(body + c.rgb * (1.0 - solid), solid + c.a * (1.0 - solid));
        float shine = max(glare.r, max(glare.g, glare.b));
        liquid = vec4(1.0 - (1.0 - liquid.rgb) * (1.0 - glare), 1.0 - (1.0 - liquid.a) * (1.0 - shine));
        c = mix(throwShade(p, f, base) * smoothstep(0.0, 30.0, min(rim.x, rim.y)), liquid, cover);
    }
    float grain = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
    c.rgb = max(c.rgb + grain / 255.0 * c.a, 0.0);
    color = c;
}
);
