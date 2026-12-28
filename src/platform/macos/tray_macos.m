#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef void (*kh_mac_tray_cb_fn)(int screen_x, int screen_y, int kind, void *user);
typedef void (*kh_mac_tray_mouse_fn)(void *ctx, float x, float y, int event_kind, int button);

/* ---- NSStatusBar item ---- */

@interface KhiyarStatusTarget : NSObject
@property (nonatomic, assign) kh_mac_tray_cb_fn cb;
@property (nonatomic, assign) void *user;
@property (nonatomic, strong) NSStatusItem *item;
- (void)onStatusClick:(id)sender;
@end

@implementation KhiyarStatusTarget
- (void)onStatusClick:(id)sender {
    (void)sender;
    if (!self.cb) return;
    NSPoint loc = [NSEvent mouseLocation];
    NSRect frame = self.item.button.window.frame;
    int sx = (int)(frame.origin.x + frame.size.width * 0.5);
    int sy = (int)frame.origin.y;
    if (frame.size.width <= 0) {
        sx = (int)loc.x;
        sy = (int)loc.y;
    }
    self.cb(sx, sy, 0, self.user);
}
@end

void *kh_mac_status_item_start(const char *icon_path, kh_mac_tray_cb_fn cb, void *user) {
    __block KhiyarStatusTarget *target = nil;
    dispatch_block_t blk = ^{
        NSStatusItem *item = [[NSStatusBar systemStatusBar] statusItemWithLength:NSSquareStatusItemLength];
        target = [[KhiyarStatusTarget alloc] init];
        target.cb = cb;
        target.user = user;
        target.item = item;
        if (icon_path && icon_path[0] != '\0') {
            NSImage *img = [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:icon_path]];
            if (img) {
                [img setSize:NSMakeSize(18, 18)];
                item.button.image = img;
            }
        }
        if (!item.button.image) {
            item.button.title = @"K";
        }
        item.button.toolTip = @"Khiyar";
        item.button.target = target;
        item.button.action = @selector(onStatusClick:);
        [item.button sendActionOn:(NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp)];
    };
    if ([NSThread isMainThread]) blk();
    else dispatch_sync(dispatch_get_main_queue(), blk);
    return (__bridge_retained void *)target;
}

void kh_mac_status_item_stop(void *handle) {
    if (!handle) return;
    KhiyarStatusTarget *target = (__bridge_transfer KhiyarStatusTarget *)handle;
    dispatch_block_t blk = ^{
        if (target.item) {
            [[NSStatusBar systemStatusBar] removeStatusItem:target.item];
            target.item = nil;
        }
    };
    if ([NSThread isMainThread]) blk();
    else dispatch_sync(dispatch_get_main_queue(), blk);
}

bool kh_mac_frontmost_app_name(char *out, size_t cap) {
    if (!out || cap < 2) return false;
    out[0] = '\0';
    NSRunningApplication *app = [[NSWorkspace sharedWorkspace] frontmostApplication];
    NSString *name = app.localizedName;
    if (!name) return false;
    const char *utf8 = [name UTF8String];
    if (!utf8) return false;
    snprintf(out, cap, "%s", utf8);
    return out[0] != '\0';
}

void kh_mac_window_set_visible(void *native_window, bool visible) {
    if (!native_window) return;
    NSWindow *win = (__bridge NSWindow *)native_window;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (visible) {
            [win makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
        } else {
            [win orderOut:nil];
        }
    });
}

void kh_mac_window_center(void *native_window) {
    if (!native_window) return;
    NSWindow *win = (__bridge NSWindow *)native_window;
    dispatch_async(dispatch_get_main_queue(), ^{
        [win center];
    });
}

void kh_mac_activate_existing_instance(void) {
    pid_t self_pid = getpid();
    for (NSRunningApplication *app in [[NSWorkspace sharedWorkspace] runningApplications]) {
        if (app.processIdentifier == self_pid) continue;
        if (app.localizedName && [app.localizedName caseInsensitiveCompare:@"Khiyar"] == NSOrderedSame) {
            [app activateWithOptions:(NSApplicationActivateAllWindows | NSApplicationActivateIgnoringOtherApps)];
            break;
        }
    }
}

/* ---- CUI-Rendered Transparent Floating NSPanel for Tray Popover ---- */

@interface KhiyarPopupView : NSView {
    CGImageRef _image;
    NSTrackingArea *_track;
}
@property (nonatomic, assign) kh_mac_tray_mouse_fn cb;
@property (nonatomic, assign) void *ctx;
- (void)setRGBA:(const void *)rgba width:(int)w height:(int)h;
@end

@implementation KhiyarPopupView
- (BOOL)isFlipped { return YES; }

- (void)dealloc {
    if (_image) CGImageRelease(_image);
}

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (_track) [self removeTrackingArea:_track];
    _track = [[NSTrackingArea alloc] initWithRect:self.bounds
                                          options:(NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways)
                                            owner:self
                                         userInfo:nil];
    [self addTrackingArea:_track];
}

- (void)setRGBA:(const void *)rgba width:(int)w height:(int)h {
    if (_image) { CGImageRelease(_image); _image = NULL; }
    if (!rgba || w <= 0 || h <= 0) return;
    NSData *data = [NSData dataWithBytes:rgba length:(NSUInteger)w * (NSUInteger)h * 4u];
    CGDataProviderRef prov = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    _image = CGImageCreate((size_t)w, (size_t)h, 8, 32, (size_t)w * 4u, cs,
                           kCGBitmapByteOrderDefault | kCGImageAlphaPremultipliedLast, prov, NULL, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(cs);
    CGDataProviderRelease(prov);
    [self setNeedsDisplay:YES];
}

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    [[NSColor clearColor] setFill];
    NSRectFill(self.bounds);
    if (!_image) return;
    CGContextRef cg = [[NSGraphicsContext currentContext] CGContext];
    CGContextSaveGState(cg);
    CGContextTranslateCTM(cg, 0, self.bounds.size.height);
    CGContextScaleCTM(cg, 1.0, -1.0);
    CGContextDrawImage(cg, self.bounds, _image);
    CGContextRestoreGState(cg);
}

- (void)mouseMoved:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (self.cb) self.cb(self.ctx, (float)p.x, (float)p.y, 0, 0);
}
- (void)mouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (self.cb) self.cb(self.ctx, (float)p.x, (float)p.y, 1, 0);
}
- (void)mouseUp:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (self.cb) self.cb(self.ctx, (float)p.x, (float)p.y, 2, 0);
}
- (void)mouseExited:(NSEvent *)e {
    (void)e;
    if (self.cb) self.cb(self.ctx, 0, 0, 3, 0);
}
- (void)keyDown:(NSEvent *)e {
    if (e.keyCode == 53 && self.cb) self.cb(self.ctx, 0, 0, 4, 0);
}
@end

@interface KhiyarPopupPanel : NSPanel <NSWindowDelegate>
@property (nonatomic, strong) KhiyarPopupView *popupView;
@end

@implementation KhiyarPopupPanel
- (BOOL)canBecomeKeyWindow { return YES; }
- (void)windowDidResignKey:(NSNotification *)n {
    (void)n;
    if (self.popupView.cb) self.popupView.cb(self.popupView.ctx, 0, 0, 4, 0);
}
@end

void *kh_mac_popup_create(int logical_w, int logical_h, kh_mac_tray_mouse_fn cb, void *ctx) {
    NSRect r = NSMakeRect(0, 0, logical_w, logical_h);
    KhiyarPopupPanel *panel = [[KhiyarPopupPanel alloc] initWithContentRect:r
                                                                  styleMask:(NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel)
                                                                    backing:NSBackingStoreBuffered
                                                                      defer:NO];
    panel.opaque = NO;
    panel.backgroundColor = [NSColor clearColor];
    panel.hasShadow = NO;
    panel.level = NSFloatingWindowLevel;
    panel.delegate = panel;
    KhiyarPopupView *view = [[KhiyarPopupView alloc] initWithFrame:r];
    view.cb = cb;
    view.ctx = ctx;
    panel.popupView = view;
    panel.contentView = view;
    return (__bridge_retained void *)panel;
}

void kh_mac_popup_destroy(void *handle) {
    if (!handle) return;
    KhiyarPopupPanel *panel = (__bridge_transfer KhiyarPopupPanel *)handle;
    [panel orderOut:nil];
}

void kh_mac_popup_show(void *handle, int screen_x, int screen_y) {
    if (!handle) return;
    KhiyarPopupPanel *panel = (__bridge KhiyarPopupPanel *)handle;
    NSSize sz = panel.frame.size;
    NSRect sf = [NSScreen mainScreen].visibleFrame;
    CGFloat x = screen_x - sz.width * 0.5;
    CGFloat y = screen_y - sz.height;
    if (x + sz.width > NSMaxX(sf)) x = NSMaxX(sf) - sz.width;
    if (x < NSMinX(sf)) x = NSMinX(sf);
    if (y < NSMinY(sf)) y = NSMinY(sf);
    panel.alphaValue = 0.0;
    [panel setFrameOrigin:NSMakePoint(x, y + 12.0)];
    [panel makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
        ctx.duration = 0.16;
        ctx.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        panel.animator.alphaValue = 1.0;
        [panel.animator setFrameOrigin:NSMakePoint(x, y)];
    } completionHandler:nil];
}

void kh_mac_popup_hide(void *handle) {
    if (!handle) return;
    KhiyarPopupPanel *panel = (__bridge KhiyarPopupPanel *)handle;
    if (!panel.isVisible) return;
    NSPoint origin = panel.frame.origin;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
        ctx.duration = 0.11;
        ctx.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseIn];
        panel.animator.alphaValue = 0.0;
        [panel.animator setFrameOrigin:NSMakePoint(origin.x, origin.y + 8.0)];
    } completionHandler:^{
        [panel orderOut:nil];
        panel.alphaValue = 1.0;
    }];
}

bool kh_mac_popup_is_visible(void *handle) {
    if (!handle) return false;
    KhiyarPopupPanel *panel = (__bridge KhiyarPopupPanel *)handle;
    return panel.isVisible ? true : false;
}

void kh_mac_popup_present_rgba(void *handle, const void *rgba, int px_w, int px_h) {
    if (!handle) return;
    KhiyarPopupPanel *panel = (__bridge KhiyarPopupPanel *)handle;
    [panel.popupView setRGBA:rgba width:px_w height:px_h];
}

float kh_mac_popup_scale(void *handle) {
    if (!handle) return 2.0f;
    KhiyarPopupPanel *panel = (__bridge KhiyarPopupPanel *)handle;
    CGFloat s = panel.backingScaleFactor;
    return s >= 1.0 ? (float)s : 1.0f;
}

#endif /* __APPLE__ */
