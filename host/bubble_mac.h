// The speech bubble. It lives in the pet's own window, above the liquid, and never takes clicks.

@interface PetBubble : NSView
@property(copy) NSString *text;
@property NSPoint tail;  // where the tail's tip is, in this view
@end

static const CGFloat kTail = 9, kPadX = 13, kPadY = 8, kWidest = 210;

static NSDictionary *bubbleFont(void) {
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.alignment = NSTextAlignmentCenter;
    NSFont *font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    NSFontDescriptor *round = [font.fontDescriptor fontDescriptorWithDesign:NSFontDescriptorSystemDesignRounded];
    return @{NSFontAttributeName: [NSFont fontWithDescriptor:round size:13] ?: font,
             NSForegroundColorAttributeName: NSColor.labelColor, NSParagraphStyleAttributeName: style};
}

@implementation PetBubble
- (NSView *)hitTest:(NSPoint)point { return nil; }
- (void)drawRect:(NSRect)dirty {
    NSRect box = NSInsetRect(self.bounds, kTail, kTail);
    CGFloat r = MIN(14, box.size.height / 2);
    NSBezierPath *shape = [NSBezierPath bezierPathWithRoundedRect:box xRadius:r yRadius:r];
    NSPoint t = self.tail, base = NSMakePoint(MAX(NSMinX(box) + r, MIN(NSMaxX(box) - r, t.x)),
                                              MAX(NSMinY(box) + r, MIN(NSMaxY(box) - r, t.y)));
    bool side = t.x < NSMinX(box) || t.x > NSMaxX(box);
    if (side) base.x = t.x < NSMinX(box) ? NSMinX(box) + 1 : NSMaxX(box) - 1;
    else base.y = t.y < NSMinY(box) ? NSMinY(box) + 1 : NSMaxY(box) - 1;
    NSBezierPath *tail = [NSBezierPath bezierPath];
    [tail moveToPoint:t];
    [tail lineToPoint:side ? NSMakePoint(base.x, base.y + 6) : NSMakePoint(base.x - 6, base.y)];
    [tail lineToPoint:side ? NSMakePoint(base.x, base.y - 6) : NSMakePoint(base.x + 6, base.y)];
    [tail closePath];
    [NSColor.windowBackgroundColor setFill];
    [shape fill];
    [tail fill];
    [self.text drawInRect:NSInsetRect(box, kPadX, kPadY) withAttributes:bubbleFont()];
}
@end

static PetBubble *gBubble;

/// Say `text` beside the blob at (x, y) in the window, on its (dx, dy) side, `gap` points from its
/// middle. `shown` fades it in from 0 to 1.
void pet_say(const char *text, size_t n, double shown, double x, double y, double dx, double dy, double gap) {
    @autoreleasepool {
        if (!gBubble) {
            gBubble = [[PetBubble alloc] initWithFrame:NSZeroRect];
            gBubble.wantsLayer = YES;
            NSShadow *shadow = [NSShadow new];
            shadow.shadowBlurRadius = 7;
            shadow.shadowOffset = NSMakeSize(0, -2);
            shadow.shadowColor = [NSColor colorWithWhite:0 alpha:0.35];
            gBubble.shadow = shadow;
            [gPanel.contentView addSubview:gBubble];
        }
        gBubble.hidden = shown <= 0;
        if (shown <= 0) return;
        NSString *line = [[NSString alloc] initWithBytes:text length:n encoding:NSUTF8StringEncoding];
        if (![line isEqual:gBubble.text]) {
            gBubble.text = line;
            NSSize fit = [line boundingRectWithSize:NSMakeSize(kWidest, 200) options:NSStringDrawingUsesLineFragmentOrigin
                                         attributes:bubbleFont()].size;
            // Steady widths keep a running clock from jittering.
            [gBubble setFrameSize:NSMakeSize(ceil(fit.width / 6) * 6 + 2 * (kPadX + kTail), ceil(fit.height) + 2 * (kPadY + kTail))];
            gBubble.needsDisplay = YES;
        }
        NSSize size = gBubble.frame.size;
        double far = gap - 8 * (1 - shown);
        NSRect f = NSMakeRect(x + dx * (far + size.width / 2) - size.width / 2,
                              y + dy * (far + size.height / 2) - size.height / 2, size.width, size.height);
        // Stay on the screen and in the window.
        NSRect area = [gPanel convertRectFromScreen:(gPanel.screen ?: NSScreen.mainScreen).visibleFrame];
        area = NSIntersectionRect(area, gPanel.contentView.bounds);
        f.origin.x = MAX(NSMinX(area), MIN(NSMaxX(area) - size.width, f.origin.x));
        f.origin.y = MAX(NSMinY(area), MIN(NSMaxY(area) - size.height, f.origin.y));
        f.origin = NSMakePoint(round(f.origin.x), round(f.origin.y));
        NSPoint tail = NSMakePoint(dx > 0 ? 0 : dx < 0 ? size.width : x - f.origin.x,
                                   dy > 0 ? 0 : dy < 0 ? size.height : y - f.origin.y);
        tail.x = MAX(0, MIN(size.width, tail.x));
        tail.y = MAX(0, MIN(size.height, tail.y));
        if (fabs(tail.x - gBubble.tail.x) + fabs(tail.y - gBubble.tail.y) > 0.5) {
            gBubble.tail = tail;
            gBubble.needsDisplay = YES;
        }
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        [gBubble setFrameOrigin:f.origin];
        gBubble.alphaValue = shown;
        [CATransaction commit];
    }
}
