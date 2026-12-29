// The liquid, drawn in two passes. The first adds every particle's blob into a field: red is a
// tight blob that finds the surface, green a broad one that swells the middle into a dome. The
// second turns the field into a height, the height into light, and paints the face on top.
// `Look` is filled by `uniforms` in look.blood; the two layouts must match.
// drop_glsl.h is the same shader for Windows and Linux; change them together.
// Positions are in points, y up, from the window's bottom left.
#include <metal_stdlib>
using namespace metal;

constant float2 LIGHT = float2(-0.61, 0.79);  // the lamp sits up and to the left

struct Look {
    float window, scale, size, surface;
    float blob, blobShare, broad, broadShare;
    float2 middle, face;
    float2 shape; float lean, blink;
    float2 gaze; float joy, surprise;
    float faceOn, faceSize, glass, lift;
    float hue, saturation, brightness, opacity;
    float shine, depth, shadow, tap;
    float2 ripple; float rippleAge, unused;
};

struct Blob { float4 at [[position]]; float2 q; float2 share [[flat]]; };

vertex Blob blob_vertex(uint v [[vertex_id]], uint i [[instance_id]], constant Look &u [[buffer(0)]],
                        const device packed_float2 *dots [[buffer(1)]]) {
    float2 q = float2(v & 1 ? 1 : -1, v & 2 ? 1 : -1);
    bool broad = i & 1;
    float2 p = (float2(dots[i / 2]) + q * (broad ? u.broad : u.blob)) / u.window * 2.0 - 1.0;
    return { float4(p, 0, 1), q, broad ? float2(0, u.broadShare) : float2(u.blobShare, 0) };
}

fragment float2 blob_fragment(Blob in [[stage_in]]) {
    float w = max(1.0 - dot(in.q, in.q), 0.0);
    return in.share * w * w;
}

struct Pixel { float4 at [[position]]; };

vertex Pixel drop_vertex(uint i [[vertex_id]]) {
    return { float4(i == 1 ? 3.0 : -1.0, i == 2 ? 3.0 : -1.0, 0, 1) };
}

// Bicubic, because a bilinear field would show its texels as facets in the highlights.
static float2 field(texture2d<float> t, float2 p, constant Look &u) {
    constexpr sampler s(filter::linear, address::clamp_to_zero);
    float2 size = float2(t.get_width(), t.get_height());
    float2 x = float2(p.x, u.window - p.y) / u.window * size - 0.5;
    float2 f = fract(x), b = floor(x), g = 1.0 - f;
    float2 w0 = g * g * g / 6.0, w1 = 2.0 / 3.0 - f * f * (2.0 - f) * 0.5;
    float2 w3 = f * f * f / 6.0, w2 = 1.0 - w0 - w1 - w3;
    float2 a = w0 + w1, c = w2 + w3;
    float2 lo = (b - 0.5 + w1 / a) / size, hi = (b + 1.5 + w3 / c) / size;
    return a.y * (a.x * t.sample(s, lo).rg + c.x * t.sample(s, float2(hi.x, lo.y)).rg)
         + c.y * (a.x * t.sample(s, float2(lo.x, hi.y)).rg + c.x * t.sample(s, hi).rg);
}

// Height in points: a rounded lip at the edge, plus a dome where there is liquid all around.
static float rise(float2 f, constant Look &u) {
    float lip = sqrt(max(1.0 - exp(-max(f.x - u.surface, 0.0) * 5.0), 0.0));
    float dome = smoothstep(0.1, 1.05, f.y);
    return u.depth * lip * (0.75 * u.blob + 0.75 * u.size * dome);
}

static float2 turn(float2 p, float a) {
    float c = cos(a), s = sin(a);
    return float2(c * p.x + s * p.y, c * p.y - s * p.x);
}

static float box(float2 p, float2 half_, float r) {
    float2 q = abs(p) - half_ + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

static float3 paint(float3 under, float3 ink, float d, float soft, float amount) {
    return mix(under, ink, amount * (1.0 - smoothstep(-soft, soft, d)));
}

static float3 dye(constant Look &u) {
    float3 k = saturate(abs(fract(u.hue + float3(0, 2.0 / 3, 1.0 / 3)) * 6.0 - 3.0) - 1.0);
    return u.brightness * mix(float3(1), k, u.saturation);
}

// `p` is in body radii from the face's middle.
static float3 face(float3 c, float3 base, float2 p, float px, constant Look &u) {
    float3 ink = base * 0.14;
    p = turn(p, u.lean) / u.faceSize;
    px /= u.faceSize;
    p = p - u.gaze * float2(0.13, 0.10) - float2(0, 0.03);
    float glad = smoothstep(0.05, 0.3, u.joy) * (1.0 - u.surprise);
    float2 m = float2(abs(p.x), p.y);

    float2 cheek = (m - float2(0.53, -0.15)) / float2(0.15, 0.095);
    float3 blush = mix(base, float3(1.0, 0.75, 0.75), 0.55);
    c = mix(c, blush, 0.6 * (0.7 + 0.3 * glad) * (1.0 - smoothstep(0.2, 1.1, length(cheek))));

    float2 e = m - float2(0.31, 0.04);
    float open = max(1.0 - u.blink, 0.09);
    float2 er = float2(0.112, 0.158 * open) * (1.0 + 0.16 * u.surprise);
    c = paint(c, ink, (length(e / er) - 1.0) * min(er.x, er.y), px, 1.0 - glad);
    float2 g = float2(p.x - sign(p.x) * 0.31, p.y - 0.04) - u.gaze * 0.022;
    float shine = (1.0 - glad) * smoothstep(0.5, 0.9, open);
    c = paint(c, float3(1), length(g - float2(-0.034, 0.062)) - 0.042, px, shine);
    c = paint(c, mix(base, float3(1), 0.75), length(g - float2(0.038, -0.06)) - 0.021, px, shine * 0.8);

    float2 a = e + float2(0, 0.06);
    float arc = a.y > 0.0 ? abs(length(a) - 0.115) : length(float2(abs(a.x) - 0.115, a.y));
    c = paint(c, ink, arc - 0.031, px, glad);

    float2 s = p - float2(0, -0.17);
    float smile = s.y < 0.0 ? abs(length(s) - 0.095) : length(float2(abs(s.x) - 0.095, s.y));
    c = paint(c, ink, smile - 0.024, px, (1.0 - glad) * (1.0 - u.surprise));
    float grin = max(length(s) - 0.15, s.y);
    c = paint(c, ink, grin - 0.015, px, glad);
    c = paint(c, float3(1.0, 0.45, 0.45), max(length(s - float2(0, -0.14)) - 0.085, grin + 0.012), px, glad);
    float2 o = (p - float2(0, -0.24)) / float2(0.066, 0.088);
    return paint(c, ink, (length(o) - 1.0) * 0.066, px, u.surprise);
}

// Light and shade on the glass itself. Premultiplied, so light can add without covering.
static float4 cast(float2 p, float2 here, float3 base, texture2d<float> t, constant Look &u) {
    float2 off = -LIGHT * u.size * (0.12 + 0.42 * u.lift);
    float2 there = field(t, p - off, u);
    float soft = smoothstep(0.12, mix(0.75, 1.1, u.lift), there.y);
    float tight = smoothstep(0.0, u.surface * 1.6, there.x) * (1.0 - u.lift) * 0.3;
    float contact = smoothstep(0.0, u.surface, here.x) * 0.2;
    float dark = u.shadow * (mix(0.42, 0.34, u.lift) * soft + tight + contact);
    // The body acts as a lens and gathers its own colour on the side away from the lamp.
    float2 q = turn((p - u.face - off) / (u.size * u.shape) + LIGHT * 1.12, atan2(-LIGHT.y, -LIGHT.x));
    float spot = exp(-(q.x * q.x / 0.05 + q.y * q.y / 0.17)) * mix(0.6, 0.35, u.lift) * u.shadow;
    dark = min(dark, 0.65) * (1.0 - 0.5 * saturate(spot));
    return float4(base * 0.08 * dark + saturate(base * 1.25 + 0.08) * spot * 0.6, dark + spot * 0.3);
}

fragment float4 drop_fragment(Pixel in [[stage_in]], constant Look &u [[buffer(0)]],
                              texture2d<float> t [[texture(0)]]) {
    float2 p = float2(in.at.x, u.window * u.scale - in.at.y) / u.scale;
    float2 f = field(t, p, u);
    float3 base = dye(u);
    float2 rim = min(p, u.window - p);
    float4 c = cast(p, f, base, t, u) * smoothstep(0.0, 30.0, min(rim.x, rim.y));

    const float reach = 2.0;
    float2 h = float2(reach, 0.0);
    float2 r = field(t, p + h, u), l = field(t, p - h, u), a = field(t, p + h.yx, u), b = field(t, p - h.yx, u);
    float steep = max(length(float2(r.x - l.x, a.x - b.x)) / (2.0 * reach), 1e-4);
    float cover = saturate((f.x - u.surface) / steep * u.scale + 0.5);
    if (cover > 0.0) {
        float high = rise(f, u);
        float3 n = normalize(float3(rise(l, u) - rise(r, u), rise(b, u) - rise(a, u), 2.0 * reach));

        // Capillary ripples: a ring packet running out from where it was touched.
        float2 away = (p - u.middle - u.ripple) / u.size;
        float far = length(away), front = far - u.rippleAge * 3.4;
        float swell = min(u.tap, 1.5) * exp(-u.rippleAge * 3.2) * exp(-front * front * 9.0) * sin(front * 19.0);
        float2 tilt = far > 1e-3 ? away / far * swell * 0.5 : float2(0);
        n = normalize(n + float3(tilt, 0));

        float up = saturate(n.z), lit = dot(n.xy, LIGHT);
        float thick = saturate(high / (1.3 * u.size * max(u.depth, 0.3)));

        // The dye absorbs more with depth, and glows where the lamp's light leaves the far side.
        float3 thin = saturate(base * 1.2 + 0.07);
        float3 d = mix(thin, base * 0.93, smoothstep(0.0, 0.7, thick));
        d *= 1.0 - 0.5 * smoothstep(0.1, 1.0, lit);
        d += (base * 0.55 + 0.1) * smoothstep(0.2, 0.92, -lit) * (0.35 + 0.65 * up);
        d *= mix(0.62, 1.0, smoothstep(0.0, 0.42, up));

        float marks = 0.0;
        if (u.faceOn > 0.5) {
            float2 q = (p - u.face) / (u.size * u.shape) + tilt * 0.07;
            float3 with = face(d, base, q, 0.8 / (u.size * u.scale) * 1.4, u);
            marks = saturate(length(with - d) * 3.0);
            d = with;
        }

        // Reflections: a soft window, its small companion, and the room along the rim.
        float2 w = turn(n.xy - LIGHT * 0.64, 0.66);
        float pane = 1.0 - smoothstep(-0.035, 0.035, box(w, float2(0.21, 0.085), 0.06));
        float dot_ = 1.0 - smoothstep(0.03, 0.075, length(n.xy - float2(-0.72, 0.22)));
        float edge = pow(1.0 - up, 3.0);
        float3 tint = mix(float3(1), base, 0.25);
        float3 glare = u.shine * (float3(1, 0.98, 0.97) * (pane * (0.78 + 0.2 * w.y / 0.085) + dot_ * 0.6)
                     + tint * (edge * (0.14 + 0.34 * smoothstep(0.3, 1.0, -lit)) + 0.10 * smoothstep(-0.2, 1.0, lit) * up));
        glare = saturate(glare);

        // Thin liquid shows more of what is behind it; ink and reflections do not.
        float solid = u.opacity * mix(0.72, 1.0, smoothstep(0.05, 0.6, thick));
        solid = max(solid, marks * 0.95);
        // Glass behind the liquid replaces the cast shadow there, so let it be seen.
        if (u.glass > 0.5) c *= 0.25;
        float3 body = saturate(d) * solid;
        float4 liquid = float4(body + c.rgb * (1.0 - solid), solid + c.a * (1.0 - solid));
        float shine = max(glare.r, max(glare.g, glare.b));
        liquid = float4(1.0 - (1.0 - liquid.rgb) * (1.0 - glare), 1.0 - (1.0 - liquid.a) * (1.0 - shine));
        c = mix(cast(p, f, base, t, u) * smoothstep(0.0, 30.0, min(rim.x, rim.y)), liquid, cover);
    }
    float grain = fract(sin(dot(in.at.xy, float2(12.9898, 78.233))) * 43758.5453) - 0.5;
    c.rgb = max(c.rgb + grain / 255.0 * c.a, 0.0);
    return c;
}
