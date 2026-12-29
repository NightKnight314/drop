// The right-click menu. A standard NSMenu runs its own event loop and would freeze the pet while
// open, so this is a small panel of buttons instead. Blood supplies the rows as text and can
// update them while the menu is open, which keeps the clock running.

@interface PetMenuPanel : NSPanel
@end
static void closeMenu(void);
@implementation PetMenuPanel
- (BOOL)canBecomeKeyWindow { return YES; }
- (void)cancelOperation:(id)sender { closeMenu(); }
@end

@interface PetMenuRow : NSButton
@end
@implementation PetMenuRow
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea *a in self.trackingAreas) [self removeTrackingArea:a];
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:self.bounds
                                                       options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways
                                                         owner:self userInfo:nil]];
}
- (void)light:(bool)on {
    self.layer.backgroundColor = on ? [NSColor.labelColor colorWithAlphaComponent:0.13].CGColor : nil;
}
- (void)mouseEntered:(NSEvent *)event { [self light:true]; }
- (void)mouseExited:(NSEvent *)event { [self light:false]; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)choose:(id)sender {
    gChosen = (int)self.tag;
    closeMenu();
}
@end

static PetMenuPanel *gMenu;
static NSMutableArray<NSView *> *gRows;
static NSString *gShape;  // the rows' actions, to tell a new layout from new wording

static void closeMenu(void) { [gMenu orderOut:nil]; }

static void fillMenu(NSString *text) {
    const CGFloat width = 232, high = 30, pad = 7;
    NSArray<NSString *> *lines = [[text stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet]
        componentsSeparatedByString:@"\n"];
    NSMutableString *shape = [NSMutableString new];
    for (NSString *line in lines) [shape appendFormat:@"%@;", [line componentsSeparatedByString:@"\t"][0]];
    bool same = [shape isEqual:gShape];
    gShape = shape;
    if (!same) {
        gRows = [NSMutableArray new];
        CGFloat total = 2 * pad;
        for (NSString *line in lines) total += line.length ? high : 11;
        NSView *body = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, width, total)];
        CGFloat y = total - pad;
        for (NSString *line in lines) {
            NSView *row;
            int act = line.intValue;
            if (!line.length) {
                y -= 11;
                NSBox *rule = [[NSBox alloc] initWithFrame:NSMakeRect(pad + 8, y + 5, width - 2 * pad - 16, 1)];
                rule.boxType = NSBoxSeparator;
                row = rule;
            } else if (act == 0) {
                y -= high;
                NSTextField *head = [NSTextField labelWithString:@""];
                head.font = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightSemibold];
                head.textColor = NSColor.secondaryLabelColor;
                head.frame = NSMakeRect(pad + 9, y + 6, width - 2 * pad - 14, 17);
                row = head;
            } else {
                y -= high;
                PetMenuRow *button = [[PetMenuRow alloc] initWithFrame:NSMakeRect(pad, y, width - 2 * pad, high)];
                button.bordered = NO;
                button.wantsLayer = YES;
                button.layer.cornerRadius = 8;
                button.alignment = NSTextAlignmentLeft;
                button.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
                button.imagePosition = NSImageLeading;
                button.imageHugsTitle = YES;
                button.contentTintColor = NSColor.labelColor;
                button.tag = act;
                button.target = button;
                button.action = @selector(choose:);
                row = button;
            }
            [body addSubview:row];
            [gRows addObject:row];
        }
        NSRect old = gMenu.frame;
        if (@available(macOS 26.0, *)) {
            NSGlassEffectView *glass = [[NSGlassEffectView alloc] initWithFrame:body.frame];
            glass.cornerRadius = 16;
            glass.contentView = body;
            // The glass leaves pale squares outside its round corners, so clip them off.
            NSView *clip = [[NSView alloc] initWithFrame:body.frame];
            clip.wantsLayer = YES;
            clip.layer.cornerRadius = 16;
            clip.layer.masksToBounds = YES;
            [clip addSubview:glass];
            gMenu.contentView = clip;
        } else {
            NSVisualEffectView *back = [[NSVisualEffectView alloc] initWithFrame:body.frame];
            back.material = NSVisualEffectMaterialMenu;
            back.state = NSVisualEffectStateActive;
            back.wantsLayer = YES;
            back.layer.cornerRadius = 12;
            [back addSubview:body];
            gMenu.contentView = back;
        }
        // Grow from the top, so an open menu doesn't jump.
        [gMenu setFrame:NSMakeRect(old.origin.x, NSMaxY(old) - total, width, total) display:YES];
    }
    for (NSUInteger i = 0; i < lines.count; i++) {
        NSArray<NSString *> *part = [lines[i] componentsSeparatedByString:@"\t"];
        if (part.count < 3) continue;
        if (part[0].intValue == 0) {
            ((NSTextField *)gRows[i]).stringValue = part[2];
        } else {
            NSButton *button = (NSButton *)gRows[i];
            NSString *title = [@"  " stringByAppendingString:part[2]];
            if ([button.title isEqual:title]) continue;
            button.title = title;
            button.accessibilityLabel = part[2];
            button.image = [NSImage imageWithSystemSymbolName:part[1] accessibilityDescription:nil];
        }
    }
}

/// Show `text` as the menu's rows. With `open` it appears at the pointer; without, it only updates
/// a menu that is already open.
void pet_menu(const char *text, size_t n, bool open) {
    @autoreleasepool {
        if (!open && !gMenu.isVisible) return;
        if (!gMenu) {
            gMenu = [[PetMenuPanel alloc] initWithContentRect:NSMakeRect(0, 0, 232, 100)
                                                    styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                                      backing:NSBackingStoreBuffered
                                                        defer:NO];
            gMenu.opaque = NO;
            gMenu.backgroundColor = NSColor.clearColor;
            gMenu.hasShadow = NO;  // a window shadow would outline the square around the round glass
            gMenu.level = NSPopUpMenuWindowLevel;
            gMenu.hidesOnDeactivate = NO;
            gMenu.releasedWhenClosed = NO;
            gMenu.collectionBehavior = gPanel.collectionBehavior;
            // A click in any other app closes it. Clicks in our own windows are seen in pet_poll.
            [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown
                                                   handler:^(NSEvent *event) { closeMenu(); }];
        }
        fillMenu([[NSString alloc] initWithBytes:text length:n encoding:NSUTF8StringEncoding]);
        if (!open) return;
        NSPoint at = NSEvent.mouseLocation;
        NSRect area = (gPanel.screen ?: NSScreen.mainScreen).visibleFrame;
        NSSize size = gMenu.frame.size;
        CGFloat x = at.x + size.width + 8 < NSMaxX(area) ? at.x + 4 : at.x - size.width - 4;
        CGFloat y = at.y - size.height - 8 > NSMinY(area) ? at.y - size.height - 4 : at.y + 4;
        y = MIN(y, NSMaxY(area) - size.height - 8);
        [gMenu setFrameOrigin:NSMakePoint(x, y)];
        [gMenu makeKeyAndOrderFront:nil];
    }
}
