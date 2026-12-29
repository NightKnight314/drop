// What the Windows and Linux hosts have in common: the list of settings, the menu's rows and the
// sound waiting to be played.
#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double clampTo(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

static char *copyText(const char *s, size_t n) {
    char *out = malloc(n + 1);
    memcpy(out, s, n);
    out[n] = 0;
    return out;
}

#define MAX_KNOBS 96
enum { SLIDE = 0, WHOLE = 1, TOGGLE = 2 };

typedef struct {
    double lo, hi, start, value;
    char *page, *label, *tip;
    int kind;
    bool absent;  // it does nothing on this system, so the panel leaves it out
} Knob;
static Knob gKnobs[MAX_KNOBS];
static int gKnobCount;

static Knob *addKnob(const char *page, size_t pn, const char *label, size_t ln, const char *tip, size_t tn,
                     double lo, double hi, double start, int32_t kind) {
    if (gKnobCount == MAX_KNOBS) return NULL;
    Knob *k = &gKnobs[gKnobCount++];
    *k = (Knob){lo, hi, start, start, copyText(page, pn), copyText(label, ln), copyText(tip, tn), kind, false};
    // Only macOS has it. At 0 the liquid casts its full shadow instead.
    if (!strcmp(k->label, "Liquid Glass")) {
        k->absent = true;
        k->start = k->value = 0;
    }
    return k;
}

static void writeKnob(const Knob *k, char *out, size_t n) {
    snprintf(out, n, k->kind == WHOLE || k->hi - k->lo > 20 ? "%.0f" : "%.2f", k->value);
}

/// The current values, in the order the settings were added.
void pet_values(double *out, size_t n) {
    for (size_t i = 0; i < n && i < (size_t)gKnobCount; i++) out[i] = gKnobs[i].value;
}

// A menu row: a choice, a heading (act 0) or a divider (empty title).
typedef struct { int act; char symbol[32], title[96]; } Row;
#define MAX_ROWS 16

static int readRows(const char *text, size_t n, Row *rows) {
    int count = 0;
    const char *end = text + n;
    while (text < end && count < MAX_ROWS) {
        const char *stop = memchr(text, '\n', (size_t)(end - text));
        if (!stop) stop = end;
        char line[160];
        size_t len = (size_t)(stop - text) < sizeof line - 1 ? (size_t)(stop - text) : sizeof line - 1;
        memcpy(line, text, len);
        line[len] = 0;
        Row *r = &rows[count++];
        *r = (Row){0};
        char *symbol = strchr(line, '\t'), *title = symbol ? strchr(symbol + 1, '\t') : NULL;
        if (title) {
            *symbol++ = *title++ = 0;
            r->act = atoi(line);
            snprintf(r->symbol, sizeof r->symbol, "%s", symbol);
            snprintf(r->title, sizeof r->title, "%s", title);
        }
        text = stop + 1;
    }
    return count;
}

// Whether two lists of rows do the same things, so an open menu only needs new wording.
static bool sameRows(const Row *a, int an, const Row *b, int bn) {
    if (an != bn) return false;
    for (int i = 0; i < an; i++)
        if (a[i].act != b[i].act || !a[i].title[0] != !b[i].title[0]) return false;
    return true;
}

// Blood writes samples from the main loop and the audio thread reads them, so neither waits.
#define RATE 48000
#define RING 48000
static float gRing[RING];
static _Atomic uint64_t gWrote, gRead;

static void takeSamples(float *to, size_t n) {
    static float last;
    uint64_t r = atomic_load_explicit(&gRead, memory_order_relaxed);
    uint64_t have = atomic_load_explicit(&gWrote, memory_order_acquire) - r;
    for (size_t i = 0; i < n; i++) {
        // Running dry fades out instead of clicking.
        last = i < have ? gRing[(r + i) % RING] : last * 0.98f;
        to[i] = last;
    }
    atomic_store_explicit(&gRead, r + (n < have ? n : have), memory_order_release);
}

static uint32_t roomFor(double seconds) {
    uint64_t waiting = atomic_load(&gWrote) - atomic_load(&gRead), want = (uint64_t)(seconds * RATE);
    return want > waiting ? (uint32_t)(want - waiting) : 0;
}

void pet_sound_play(const float *samples, size_t n) {
    uint64_t w = atomic_load_explicit(&gWrote, memory_order_relaxed);
    size_t room = RING - (size_t)(w - atomic_load_explicit(&gRead, memory_order_acquire));
    if (n > room) n = room;
    for (size_t i = 0; i < n; i++) gRing[(w + i) % RING] = samples[i];
    atomic_store_explicit(&gWrote, w + n, memory_order_release);
}
