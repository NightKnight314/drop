// The settings panel, one page per tab. Blood lists the settings once through `pet_knob`; the
// panel remembers changes between runs and hands the current values back through `pet_values`.
#define MAX_KNOBS 96

enum { SLIDE = 0, WHOLE = 1, TOGGLE = 2 };

static struct {
    double lo, hi, start, value;
    __strong NSString *page, *label, *tip;
    __strong NSControl *control;
    __strong NSTextField *readout;
    int kind;
} gKnobs[MAX_KNOBS];
static int gKnobCount;
static NSPanel *gSettings;
static NSMutableArray<NSString *> *gPageNames;
static NSMutableArray<NSView *> *gPages;
static NSSegmentedControl *gTabs;

static NSUserDefaults *saved(void) {
    static NSUserDefaults *d;
    if (!d) d = [[NSUserDefaults alloc] initWithSuiteName:@"drop.pet"];
    return d;
}

static void showKnob(int i) {
    double v = gKnobs[i].value, span = gKnobs[i].hi - gKnobs[i].lo;
    gKnobs[i].control.doubleValue = v;
    gKnobs[i].readout.stringValue = [NSString stringWithFormat:gKnobs[i].kind == WHOLE || span > 20 ? @"%.0f" : @"%.2f", v];
}

// NSSlider normally runs its own event loop until the mouse is let go, which would freeze the pet
// just when you want to watch it change. This one follows ordinary drag events instead.
@interface PetSlider : NSSlider
@end
@implementation PetSlider
- (void)follow:(NSEvent *)event {
    CGFloat knob = 8, x = [self convertPoint:event.locationInWindow fromView:nil].x;
    double k = (x - knob) / (self.bounds.size.width - 2 * knob);
    self.doubleValue = self.minValue + MAX(0, MIN(1, k)) * (self.maxValue - self.minValue);
    [self sendAction:self.action to:self.target];
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)mouseDown:(NSEvent *)event { [self follow:event]; }
- (void)mouseDragged:(NSEvent *)event { [self follow:event]; }
- (void)mouseUp:(NSEvent *)event {}
@end

@interface PetSettings : NSObject
@end
@implementation PetSettings
- (void)change:(NSControl *)sender {
    int i = (int)sender.tag;
    gKnobs[i].value = gKnobs[i].kind == WHOLE ? round(sender.doubleValue) : sender.doubleValue;
    showKnob(i);
    [saved() setDouble:gKnobs[i].value forKey:gKnobs[i].label];
}
- (void)turn:(id)sender {
    for (NSUInteger i = 0; i < gPages.count; i++) gPages[i].hidden = (NSInteger)i != gTabs.selectedSegment;
}
- (void)resetFrom:(NSString *)page {
    for (int i = 0; i < gKnobCount; i++) {
        if (page && ![gKnobs[i].page isEqual:page]) continue;
        gKnobs[i].value = gKnobs[i].start;
        showKnob(i);
        [saved() removeObjectForKey:gKnobs[i].label];
    }
}
- (void)resetPage:(id)sender { [self resetFrom:gPageNames[gTabs.selectedSegment]]; }
- (void)resetAll:(id)sender { [self resetFrom:nil]; }
@end

@interface PetPage : NSView
@end
@implementation PetPage
- (BOOL)isFlipped { return YES; }
@end

static void buildSettings(void) {
    static PetSettings *owner;
    owner = [PetSettings new];
    const CGFloat width = 470, row = 29, head = 52, foot = 50;
    gPageNames = [NSMutableArray new];
    gPages = [NSMutableArray new];
    CGFloat tallest = 0;
    NSMutableArray<NSNumber *> *ends = [NSMutableArray new];
    for (int i = 0; i < gKnobCount; i++) {
        NSUInteger p = [gPageNames indexOfObject:gKnobs[i].page];
        if (p == NSNotFound) {
            p = gPageNames.count;
            [gPageNames addObject:gKnobs[i].page];
            [gPages addObject:[[PetPage alloc] initWithFrame:NSZeroRect]];
            [ends addObject:@4];
        }
        CGFloat y = ends[p].doubleValue;
        ends[p] = @(y + row);
        tallest = MAX(tallest, y + row);
        NSTextField *label = [NSTextField labelWithString:gKnobs[i].label];
        label.alignment = NSTextAlignmentRight;
        label.frame = NSMakeRect(16, y + 5, 118, 17);
        label.toolTip = gKnobs[i].tip;
        [gPages[p] addSubview:label];
        NSControl *control;
        if (gKnobs[i].kind == TOGGLE) {
            NSButton *box = [NSButton checkboxWithTitle:@"" target:owner action:@selector(change:)];
            box.frame = NSMakeRect(146, y + 4, 24, 20);
            control = box;
        } else {
            PetSlider *slider = [[PetSlider alloc] initWithFrame:NSMakeRect(144, y + 3, 240, 22)];
            slider.minValue = gKnobs[i].lo;
            slider.maxValue = gKnobs[i].hi;
            slider.target = owner;
            slider.action = @selector(change:);
            control = slider;
            NSTextField *readout = [NSTextField labelWithString:@""];
            readout.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular];
            readout.textColor = NSColor.secondaryLabelColor;
            readout.alignment = NSTextAlignmentRight;
            readout.frame = NSMakeRect(390, y + 6, 58, 16);
            [gPages[p] addSubview:readout];
            gKnobs[i].readout = readout;
        }
        control.tag = i;
        control.toolTip = gKnobs[i].tip;
        control.accessibilityLabel = gKnobs[i].label;
        control.accessibilityHelp = gKnobs[i].tip;
        gKnobs[i].control = control;
        [gPages[p] addSubview:control];
        showKnob(i);
    }
    CGFloat high = tallest + 10;
    NSView *content = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, width, head + high + foot)];
    gTabs = [NSSegmentedControl segmentedControlWithLabels:gPageNames trackingMode:NSSegmentSwitchTrackingSelectOne
                                                    target:owner action:@selector(turn:)];
    gTabs.selectedSegment = 0;
    [gTabs sizeToFit];
    gTabs.frame = NSMakeRect(round((width - gTabs.frame.size.width) / 2), foot + high + 14, gTabs.frame.size.width, 26);
    [content addSubview:gTabs];
    for (NSView *page in gPages) {
        page.frame = NSMakeRect(0, foot, width, high);
        [content addSubview:page];
    }
    [owner turn:nil];
    NSButton *page = [NSButton buttonWithTitle:@"Reset This Page" target:owner action:@selector(resetPage:)];
    page.frame = NSMakeRect(14, 11, 134, 30);
    page.toolTip = @"Put the settings on this page back to how they started.";
    [content addSubview:page];
    NSButton *all = [NSButton buttonWithTitle:@"Reset Everything" target:owner action:@selector(resetAll:)];
    all.frame = NSMakeRect(width - 148, 11, 134, 30);
    all.toolTip = @"Put every setting on every page back to how it started.";
    [content addSubview:all];

    gSettings = [[NSPanel alloc] initWithContentRect:content.frame
                                           styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                     NSWindowStyleMaskUtilityWindow | NSWindowStyleMaskNonactivatingPanel
                                             backing:NSBackingStoreBuffered
                                               defer:NO];
    gSettings.title = @"Drop Settings";
    gSettings.contentView = content;
    gSettings.level = NSFloatingWindowLevel;
    gSettings.hidesOnDeactivate = NO;
    gSettings.releasedWhenClosed = NO;
    gSettings.allowsToolTipsWhenApplicationIsInactive = YES;
    gSettings.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
}

/// Open the settings beside the pointer, on whichever side has room.
void pet_settings(void) {
    @autoreleasepool {
        if (!gSettings) buildSettings();
        if (!gSettings.isVisible) {
            NSPoint at = NSEvent.mouseLocation;
            NSRect area = (gPanel.screen ?: NSScreen.mainScreen).visibleFrame;
            NSSize size = gSettings.frame.size;
            CGFloat x = at.x + 120 + size.width < NSMaxX(area) ? at.x + 120 : at.x - 120 - size.width;
            CGFloat y = MAX(NSMinY(area) + 10, MIN(at.y, NSMaxY(area) - size.height - 10));
            [gSettings setFrameOrigin:NSMakePoint(MAX(NSMinX(area) + 10, x), y)];
        }
        [gSettings makeKeyAndOrderFront:nil];
    }
}

/// Add a setting. Its saved value wins over `start` if it is still in range.
void pet_knob(const char *page, size_t pn, const char *label, size_t ln, const char *tip, size_t tn,
              double lo, double hi, double start, int32_t kind) {
    @autoreleasepool {
        if (gKnobCount == MAX_KNOBS) return;
        int i = gKnobCount++;
        gKnobs[i].page = [[NSString alloc] initWithBytes:page length:pn encoding:NSUTF8StringEncoding];
        gKnobs[i].label = [[NSString alloc] initWithBytes:label length:ln encoding:NSUTF8StringEncoding];
        gKnobs[i].tip = [[NSString alloc] initWithBytes:tip length:tn encoding:NSUTF8StringEncoding];
        gKnobs[i].lo = lo;
        gKnobs[i].hi = hi;
        gKnobs[i].start = gKnobs[i].value = start;
        gKnobs[i].kind = kind;
        if ([saved() objectForKey:gKnobs[i].label])
            gKnobs[i].value = MAX(lo, MIN(hi, [saved() doubleForKey:gKnobs[i].label]));
    }
}

/// The current values, in the order the settings were added.
void pet_values(double *out, size_t n) {
    for (size_t i = 0; i < n && i < (size_t)gKnobCount; i++) out[i] = gKnobs[i].value;
}
