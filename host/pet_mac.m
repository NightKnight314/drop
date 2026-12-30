// The macOS side of the pet: a see-through window that floats over everything, the pointer,
// Liquid Glass and Metal, with the menu, settings, speech bubble and sound in the headers below. It holds no behaviour; Blood decides what happens and
// calls these functions each frame.
#import <AppKit/AppKit.h>
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

static const char kShader[] = {
#embed "drop.metal"
    , 0};

static id<MTLDevice> gDevice;
static id<MTLCommandQueue> gQueue;
static id<MTLRenderPipelineState> gPipeline, gBlobs;
static id<MTLTexture> gField;
// Hundreds of blobs add up in the field, and 16 bits leave grain in the highlights. Every Apple GPU
// can blend 32-bit floats, but only newer ones can filter them.
static MTLPixelFormat fieldFormat(void) {
    return gDevice.supports32BitFloatFiltering ? MTLPixelFormatRG32Float : MTLPixelFormatRG16Float;
}
static NSPanel *gPanel;
static CAMetalLayer *gLayer;
static double gSize;
static bool gDown, gPressed, gRight;
static int gChosen;
static NSPoint gPressedAt;
static NSView *gGlassHolder;          // cut to the liquid's outline
static NSView *gGlass;
static CAShapeLayer *gCut;


@interface PetPanel : NSPanel
@end
@implementation PetPanel
- (BOOL)canBecomeKeyWindow { return NO; }
- (NSRect)constrainFrameRect:(NSRect)frame toScreen:(NSScreen *)screen { return frame; }
@end

@interface PetView : NSView
@end
@implementation PetView
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)mouseDown:(NSEvent *)event {
    gDown = gPressed = true;
    gPressedAt = NSEvent.mouseLocation;
}
- (void)mouseUp:(NSEvent *)event { gDown = false; }
- (void)rightMouseDown:(NSEvent *)event { gRight = true; }
@end

static bool openMetal(void) {
    if (gPipeline) return true;
    gDevice = MTLCreateSystemDefaultDevice();
    if (!gDevice) return false;
    gQueue = [gDevice newCommandQueue];
    NSError *error = nil;
    id<MTLLibrary> library = [gDevice newLibraryWithSource:@(kShader) options:nil error:&error];
    if (!library) {
        fprintf(stderr, "drop: shader: %s\n", error.localizedDescription.UTF8String);
        return false;
    }
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [library newFunctionWithName:@"drop_vertex"];
    d.fragmentFunction = [library newFunctionWithName:@"drop_fragment"];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    gPipeline = [gDevice newRenderPipelineStateWithDescriptor:d error:&error];
    d.vertexFunction = [library newFunctionWithName:@"blob_vertex"];
    d.fragmentFunction = [library newFunctionWithName:@"blob_fragment"];
    d.colorAttachments[0].pixelFormat = fieldFormat();
    d.colorAttachments[0].blendingEnabled = YES;
    d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
    d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
    if (gPipeline) gBlobs = [gDevice newRenderPipelineStateWithDescriptor:d error:&error];
    if (!gBlobs) fprintf(stderr, "drop: pipeline: %s\n", error.localizedDescription.UTF8String);
    return gBlobs != nil;
}

static id<MTLRenderCommandEncoder> pass(id<MTLCommandBuffer> commands, id<MTLTexture> target) {
    MTLRenderPassDescriptor *p = [MTLRenderPassDescriptor renderPassDescriptor];
    p.colorAttachments[0].texture = target;
    p.colorAttachments[0].loadAction = MTLLoadActionClear;
    p.colorAttachments[0].storeAction = MTLStoreActionStore;
    p.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    return [commands renderCommandEncoderWithDescriptor:p];
}

static void encode(id<MTLCommandBuffer> commands, id<MTLTexture> target, const float *u, size_t n,
                   const float *dots, size_t m) {
    size_t side = (size_t)u[0];
    if (!gField) {
        // One texel a point: the field is smooth, and the shader samples it bicubically.
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fieldFormat()
                                                                                     width:side height:side mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        d.storageMode = MTLStorageModePrivate;
        gField = [gDevice newTextureWithDescriptor:d];
    }
    id<MTLRenderCommandEncoder> e = pass(commands, gField);
    if (m >= 2) {
        id<MTLBuffer> buffer = [gDevice newBufferWithBytes:dots length:m * sizeof(float) options:0];
        [e setRenderPipelineState:gBlobs];
        [e setVertexBytes:u length:n * sizeof(float) atIndex:0];
        [e setVertexBuffer:buffer offset:0 atIndex:1];
        // Each particle is drawn twice: its tight blob, then its broad one.
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:m];
    }
    [e endEncoding];
    e = pass(commands, target);
    [e setRenderPipelineState:gPipeline];
    [e setFragmentBytes:u length:n * sizeof(float) atIndex:0];
    [e setFragmentTexture:gField atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
}

#include "bubble_mac.h"
#include "menu_mac.h"
#include "settings_mac.h"
#include "sound_mac.h"

/// Open the window, `size` points square. Returns 0 on success.
int32_t pet_open(double size) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        if (!openMetal()) return 1;
        gSize = size;
        gPanel = [[PetPanel alloc] initWithContentRect:NSMakeRect(0, 0, size, size)
                                             styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                               backing:NSBackingStoreBuffered
                                                 defer:NO];
        gPanel.opaque = NO;
        gPanel.backgroundColor = NSColor.clearColor;
        gPanel.hasShadow = NO;
        gPanel.level = NSFloatingWindowLevel;
        gPanel.hidesOnDeactivate = NO;
        gPanel.releasedWhenClosed = NO;
        gPanel.ignoresMouseEvents = YES;
        gPanel.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces |
                                    NSWindowCollectionBehaviorFullScreenAuxiliary |
                                    NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
        PetView *view = [[PetView alloc] initWithFrame:NSMakeRect(0, 0, size, size)];
        gLayer = [CAMetalLayer layer];
        gLayer.device = gDevice;
        gLayer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        gLayer.opaque = NO;
        gLayer.maximumDrawableCount = 2;
        CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        gLayer.colorspace = srgb;
        CGColorSpaceRelease(srgb);
        view.layer = gLayer;
        view.wantsLayer = YES;
        NSView *root = [[NSView alloc] initWithFrame:view.frame];
        root.wantsLayer = YES;
        if (@available(macOS 26.0, *)) {
            gGlassHolder = [[NSView alloc] initWithFrame:view.frame];
            gGlassHolder.wantsLayer = YES;
            gCut = [CAShapeLayer layer];
            gGlassHolder.layer.mask = gCut;
            NSGlassEffectView *glass = [[NSGlassEffectView alloc] initWithFrame:NSMakeRect(0, 0, 100, 100)];
            glass.style = NSGlassEffectViewStyleClear;
            gGlass = glass;
            [gGlassHolder addSubview:glass];
            [root addSubview:gGlassHolder];
        }
        [root addSubview:view];
        gPanel.contentView = root;
        return 0;
    }
}

/// Handle events for `wait` seconds, then report into `out`:
/// pointer x, y; button down; newly pressed; press x, y; menu choice or 0; screen left, bottom,
/// right, top; scale; newly right-clicked.
void pet_poll(double wait, double *out, size_t n) {
    @autoreleasepool {
        if (n < 13) return;
        NSDate *until = [NSDate dateWithTimeIntervalSinceNow:wait];
        for (;;) {
            NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                untilDate:until
                                                   inMode:NSDefaultRunLoopMode
                                                  dequeue:YES];
            if (!event) break;
            bool click = event.type == NSEventTypeLeftMouseDown || event.type == NSEventTypeRightMouseDown;
            bool dismiss = click && gMenu.isVisible && event.window != gMenu;
            [NSApp sendEvent:event];
            if (dismiss) {
                closeMenu();
                gRight = false;  // right-clicking again closes the menu instead of reopening it
            }
        }
        // A release can be lost when another app takes over mid-drag.
        if (gDown && !(NSEvent.pressedMouseButtons & 1)) gDown = false;
        NSPoint mouse = NSEvent.mouseLocation;
        NSScreen *screen = gPanel.isVisible ? gPanel.screen : NSScreen.mainScreen;
        NSRect area = (screen ?: NSScreen.screens.firstObject).visibleFrame;
        // A drag may cross to any screen.
        if (gDown) for (NSScreen *s in NSScreen.screens) area = NSUnionRect(area, s.visibleFrame);
        double scale = (screen ?: NSScreen.screens.firstObject).backingScaleFactor;
        double report[13] = {mouse.x, mouse.y, gDown, gPressed, gPressedAt.x, gPressedAt.y, gChosen,
                             NSMinX(area), NSMinY(area), NSMaxX(area), NSMaxY(area), scale, gRight};
        memcpy(out, report, sizeof report);
        gPressed = gRight = false;
        gChosen = 0;
    }
}

/// Fit the glass to `edge`, x and y pairs around the liquid. No points means no glass.
static void cutGlass(const double *edge, size_t n) {
    if (!gGlass) return;
    gGlassHolder.hidden = n < 6;
    if (n < 6) return;
    CGMutablePathRef path = CGPathCreateMutable();
    CGPathAddLines(path, NULL, (const CGPoint *)edge, n / 2);
    CGPathCloseSubpath(path);
    // The glass can only be a rounded rectangle, so it overshoots and the outline does the cutting.
    CGRect r = CGRectInset(CGRectIntegral(CGPathGetBoundingBox(path)), -10, -10);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    gCut.path = path;
    gGlass.frame = r;
    if (@available(macOS 26.0, *))
        ((NSGlassEffectView *)gGlass).cornerRadius = MIN(r.size.width, r.size.height) * 0.25;
    [CATransaction commit];
    CGPathRelease(path);
}

/// Move the window's corner to (x, y) and draw. `solid` lets the window take clicks; otherwise they
/// pass through to whatever is below.
void pet_show(const float *u, size_t n, const float *dots, size_t m, const double *edge, size_t en,
              double x, double y, bool solid) {
    @autoreleasepool {
        [gPanel setFrameOrigin:NSMakePoint(x, y)];
        if (gPanel.ignoresMouseEvents == solid) gPanel.ignoresMouseEvents = !solid;
        if (!gPanel.isVisible) [gPanel orderFrontRegardless];
        else if (!(gPanel.occlusionState & NSWindowOcclusionStateVisible)) {
            [NSThread sleepForTimeInterval:1.0 / 60];
            return;
        }
        cutGlass(edge, en);
        double scale = u[1];
        gLayer.contentsScale = scale;
        gLayer.drawableSize = CGSizeMake(gSize * scale, gSize * scale);
        id<CAMetalDrawable> drawable = [gLayer nextDrawable];
        if (!drawable) return;
        id<MTLCommandBuffer> commands = [gQueue commandBuffer];
        encode(commands, drawable.texture, u, n, dots, m);
        [commands presentDrawable:drawable];
        [commands commit];
    }
}

/// Keep macOS from slowing the app down while a timer runs.
void pet_busy(bool on) {
    @autoreleasepool {
        static id<NSObject> hold;
        if (on && !hold)
            hold = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                                reason:@"Pomodoro timer"];
        if (!on && hold) {
            [NSProcessInfo.processInfo endActivity:hold];
            hold = nil;
        }
    }
}

/// Draw off screen into cell `cell` of a contact sheet over a sample desktop, and write the PNG
/// after the last cell. Returns 0 on success.
int32_t pet_shot(const float *u, size_t n, const float *dots, size_t m, uint32_t cell, uint32_t cols, uint32_t rows,
                 const char *path, size_t pathLen) {
    @autoreleasepool {
        static uint8_t *sheet;
        static size_t sheetWide, sheetHigh;
        if (cell >= cols * rows || !openMetal()) return 1;
        size_t side = (size_t)(u[0] * u[1]), wide = side * cols, high = side * rows;
        if (!sheet || wide != sheetWide || high != sheetHigh) {
            free(sheet);
            sheet = calloc(wide * high, 4);
            sheetWide = wide, sheetHigh = high;
        }
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     width:side height:side mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget;
        d.storageMode = MTLStorageModeShared;
        id<MTLTexture> target = [gDevice newTextureWithDescriptor:d];
        id<MTLCommandBuffer> commands = [gQueue commandBuffer];
        encode(commands, target, u, n, dots, m);
        [commands commit];
        [commands waitUntilCompleted];
        uint8_t *px = malloc(side * side * 4);
        [target getBytes:px bytesPerRow:side * 4 fromRegion:MTLRegionMake2D(0, 0, side, side) mipmapLevel:0];
        for (size_t y = 0; y < side; y++)
            for (size_t x = 0; x < side; x++) {
                uint8_t *s = px + (y * side + x) * 4;
                uint8_t *t = sheet + ((cell / cols * side + y) * wide + cell % cols * side + x) * 4;
                bool ink = y % 36 > 24 && x > 40 && x < side - 90 && (x / 9 + y / 36) % 6;
                int page = cell % 2 ? (ink ? 120 : 34) : (ink ? 110 : 246);
                for (int k = 0; k < 3; k++) t[k] = MIN(255, s[k] + page * (255 - s[3]) / 255);
                t[3] = 255;
            }
        free(px);
        if (cell + 1 < cols * rows) return 0;
        CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = CGBitmapContextCreate(sheet, wide, high, 8, wide * 4, rgb,
                                                     kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little);
        CGImageRef image = CGBitmapContextCreateImage(context);
        NSString *file = [[NSString alloc] initWithBytes:path length:pathLen encoding:NSUTF8StringEncoding];
        CGImageDestinationRef out = CGImageDestinationCreateWithURL((__bridge CFURLRef)[NSURL fileURLWithPath:file],
                                                                    CFSTR("public.png"), 1, NULL);
        bool ok = false;
        if (out) {
            CGImageDestinationAddImage(out, image, NULL);
            ok = CGImageDestinationFinalize(out);
            CFRelease(out);
        }
        CGImageRelease(image);
        CGContextRelease(context);
        CGColorSpaceRelease(rgb);
        free(sheet);
        sheet = NULL;
        return ok ? 0 : 2;
    }
}
