// Plays the samples Blood makes. Blood writes into a ring from the main loop and the audio thread
// reads from it, so the audio thread never waits.
#import <AVFoundation/AVFoundation.h>
#import <stdatomic.h>

#define RING 48000

static float gRing[RING];
static _Atomic uint64_t gWrote, gRead;
static AVAudioEngine *gEngine;
static bool gSoundFailed;

static bool startSound(void) {
    if (gSoundFailed) return false;
    if (!gEngine) {
        AVAudioFormat *mono = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000 channels:1];
        AVAudioSourceNode *source = [[AVAudioSourceNode alloc]
            initWithFormat:mono
               renderBlock:^OSStatus(BOOL *silence, const AudioTimeStamp *time, AVAudioFrameCount n, AudioBufferList *out) {
                   static float last;
                   float *to = out->mBuffers[0].mData;
                   uint64_t r = atomic_load_explicit(&gRead, memory_order_relaxed);
                   uint64_t have = atomic_load_explicit(&gWrote, memory_order_acquire) - r;
                   for (AVAudioFrameCount i = 0; i < n; i++) {
                       // Running dry fades out instead of clicking.
                       last = i < have ? gRing[(r + i) % RING] : last * 0.98f;
                       to[i] = last;
                   }
                   atomic_store_explicit(&gRead, r + MIN(have, n), memory_order_release);
                   return noErr;
               }];
        gEngine = [AVAudioEngine new];
        [gEngine attachNode:source];
        [gEngine connect:source to:gEngine.mainMixerNode format:mono];
    }
    // The engine also stops by itself when the output device changes, and is started again here.
    if (!gEngine.isRunning) {
        NSError *error = nil;
        if (![gEngine startAndReturnError:&error]) {
            fprintf(stderr, "drop: no sound: %s\n", error.localizedDescription.UTF8String);
            gSoundFailed = true;
            return false;
        }
    }
    return true;
}

/// How many samples to make so that `seconds` are waiting to be played. Wakes the audio up.
uint32_t pet_sound_room(double seconds) {
    @autoreleasepool {
        if (!startSound()) return 0;
        uint64_t waiting = atomic_load(&gWrote) - atomic_load(&gRead), want = (uint64_t)(seconds * 48000);
        return want > waiting ? (uint32_t)(want - waiting) : 0;
    }
}

void pet_sound_play(const float *samples, size_t n) {
    uint64_t w = atomic_load_explicit(&gWrote, memory_order_relaxed);
    size_t room = RING - (size_t)(w - atomic_load_explicit(&gRead, memory_order_acquire));
    if (n > room) n = room;
    for (size_t i = 0; i < n; i++) gRing[(w + i) % RING] = samples[i];
    atomic_store_explicit(&gWrote, w + n, memory_order_release);
}

/// Let the audio hardware sleep.
void pet_sound_rest(void) {
    @autoreleasepool {
        if (gEngine.isRunning) [gEngine pause];
    }
}
