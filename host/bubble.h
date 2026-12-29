// The speech bubble for Windows and Linux, painted straight into the pet's picture. The system
// draws the words into a mask; everything around them is worked out here. Lengths are in points
// with y up, like bubble_mac.h, whose layout this follows.

typedef struct { uint8_t *cover; int w, h; } Words;  // how much ink each pixel has, top row first
typedef struct { float r, g, b; } Ink;

static struct { double shown, x, y, dx, dy, gap; Words words; char *text; } gSay;

static const double kTail = 9, kPadX = 13, kPadY = 8;
#define BUBBLE_WIDEST 210

typedef struct { double x, y; } Pt;

static double sideOf(Pt p, Pt a, Pt b) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); }
static double toEdge(Pt p, Pt a, Pt b) {
    double ex = b.x - a.x, ey = b.y - a.y, l = ex * ex + ey * ey;
    double k = l > 0 ? clampTo(((p.x - a.x) * ex + (p.y - a.y) * ey) / l, 0, 1) : 0;
    return hypot(p.x - a.x - k * ex, p.y - a.y - k * ey);
}
// Distance to a triangle, negative inside.
static double toTail(Pt p, const Pt t[3]) {
    double d = fmin(toEdge(p, t[0], t[1]), fmin(toEdge(p, t[1], t[2]), toEdge(p, t[2], t[0])));
    double a = sideOf(p, t[0], t[1]), b = sideOf(p, t[1], t[2]), c = sideOf(p, t[2], t[0]);
    return (a > 0 && b > 0 && c > 0) || (a < 0 && b < 0 && c < 0) ? -d : d;
}
static double toBox(Pt p, double w, double h, double r) {  // centred on the origin
    double x = fabs(p.x) - w / 2 + r, y = fabs(p.y) - h / 2 + r;
    return hypot(fmax(x, 0), fmax(y, 0)) + fmin(fmax(x, y), 0) - r;
}

/// Paint the bubble over `px`, a premultiplied BGRA square of `side` pixels. It stays within
/// `lo`..`hi`, the part of the window that is on the screen.
static void paintBubble(uint8_t *px, int side, double scale, Pt lo, Pt hi, Ink paper, Ink ink) {
    if (gSay.shown <= 0 || !gSay.words.cover) return;
    double tw = gSay.words.w / scale, th = gSay.words.h / scale, high = side / scale;
    // Steady widths keep a running clock from jittering.
    double w = ceil(tw / 6) * 6 + 2 * (kPadX + kTail), h = ceil(th) + 2 * (kPadY + kTail);
    double away = gSay.gap - 8 * (1 - gSay.shown);
    double x = gSay.x + gSay.dx * (away + w / 2) - w / 2, y = gSay.y + gSay.dy * (away + h / 2) - h / 2;
    x = round(fmax(lo.x, fmin(hi.x - w, x)));
    y = round(fmax(lo.y, fmin(hi.y - h, y)));
    Pt mid = {x + w / 2, y + h / 2};
    double bw = w - 2 * kTail, bh = h - 2 * kTail, r = fmin(14, bh / 2);
    // Where the tail points, seen from the bubble's middle, and where it leaves the box.
    Pt tip = {gSay.dx > 0 ? -w / 2 : gSay.dx < 0 ? w / 2 : clampTo(gSay.x - mid.x, -w / 2, w / 2),
              gSay.dy > 0 ? -h / 2 : gSay.dy < 0 ? h / 2 : clampTo(gSay.y - mid.y, -h / 2, h / 2)};
    Pt root = {clampTo(tip.x, r - bw / 2, bw / 2 - r), clampTo(tip.y, r - bh / 2, bh / 2 - r)};
    bool across = fabs(tip.x) > bw / 2;
    if (across) root.x = copysign(bw / 2 - 1, tip.x);
    else root.y = copysign(bh / 2 - 1, tip.y);
    Pt tail[3] = {tip, across ? (Pt){root.x, root.y + 6} : (Pt){root.x - 6, root.y},
                  across ? (Pt){root.x, root.y - 6} : (Pt){root.x + 6, root.y}};

    int left = (int)floor(x * scale), right = (int)ceil((x + w) * scale);
    int top = (int)floor((high - y - h) * scale), bottom = (int)ceil((high - y) * scale);
    int tx = (int)round((mid.x - tw / 2) * scale), ty = (int)round((high - mid.y - th / 2) * scale);
    for (int j = top < 0 ? 0 : top; j < bottom && j < side; j++) {
        for (int i = left < 0 ? 0 : left; i < right && i < side; i++) {
            Pt p = {(i + 0.5) / scale - mid.x, high - (j + 0.5) / scale - mid.y};
            double d = fmin(toBox(p, bw, bh, r), toTail(p, tail));
            double body = clampTo(0.5 - d * scale, 0, 1);
            double under = fmax(toBox((Pt){p.x, p.y + 2}, bw, bh, r), 0) / 4.2;
            double shade = 0.3 * exp(-under * under) * (1 - body);
            int mx = i - tx, my = j - ty;
            double word = mx >= 0 && my >= 0 && mx < gSay.words.w && my < gSay.words.h
                              ? gSay.words.cover[my * gSay.words.w + mx] / 255.0 : 0;
            double a = (body + shade) * gSay.shown, on = body * gSay.shown;
            uint8_t *to = px + ((size_t)j * (size_t)side + (size_t)i) * 4;
            double bgr[3] = {paper.b + (ink.b - paper.b) * word, paper.g + (ink.g - paper.g) * word,
                             paper.r + (ink.r - paper.r) * word};
            for (int k = 0; k < 3; k++) to[k] = (uint8_t)(bgr[k] * on * 255 + to[k] * (1 - a) + 0.5);
            to[3] = (uint8_t)(a * 255 + to[3] * (1 - a) + 0.5);
        }
    }
}

static Words drawWords(const char *text);  // the host's: up to BUBBLE_WIDEST points wide, centred

/// Say `text` beside the blob at (x, y) in the window, on its (dx, dy) side, `gap` points from its
/// middle. `shown` fades it in from 0 to 1. It appears with the next picture.
void pet_say(const char *text, size_t n, double shown, double x, double y, double dx, double dy, double gap) {
    gSay.shown = shown;
    gSay.x = x, gSay.y = y, gSay.dx = dx, gSay.dy = dy, gSay.gap = gap;
    if (shown <= 0 || (gSay.text && strlen(gSay.text) == n && !memcmp(gSay.text, text, n))) return;
    free(gSay.text);
    free(gSay.words.cover);
    gSay.text = copyText(text, n);
    gSay.words = drawWords(gSay.text);
}
