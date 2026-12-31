// The Mac window: the display and its LED strips drawn from above, with the
// mouse as a finger. The firmware runs in its own thread behind it.
#import <Cocoa/Cocoa.h>
#include <pthread.h>

#include <iostream>
#include <string>

#include "sim.h"

void setup();
void loop();

namespace {
// Drawing size. The window scales it to fit.
constexpr CGFloat VW = 760, VH = 800;
const CGRect GLASS = CGRectMake(140, 26, 480, 320);       // the screen, 1:1
const CGRect SCREENBOX = CGRectMake(116, 8, 528, 372);    // its housing
const CGRect BODY = CGRectMake(20, 356, 720, 426);        // stadium body
const CGRect OPENING = CGRectMake(76, 404, 608, 330);     // hole in the top
const CGRect FIELD = CGRectMake(137, 455, 486, 228);      // between the field LEDs (goal line to goal line plus end zones)

// The field strip as fitted: from the top-right corner, clockwise. These are
// the counts the firmware assumes until it's calibrated (leds.cpp).
constexpr int F_RIGHT = 22, F_BOTTOM = 70, F_LEFT = 92, F_COUNT = 140;
constexpr int STAND = 180;

CGPoint lerp(CGPoint a, CGPoint b, CGFloat t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }

CGPoint fieldLed(int i) {
  CGRect r = CGRectInset(FIELD, -8, -8);
  CGPoint tl = r.origin, tr = {CGRectGetMaxX(r), r.origin.y}, br = {CGRectGetMaxX(r), CGRectGetMaxY(r)},
          bl = {r.origin.x, CGRectGetMaxY(r)};
  if (i <= F_RIGHT) return lerp(tr, br, i / (CGFloat)F_RIGHT);
  if (i <= F_BOTTOM) return lerp(br, bl, (i - F_RIGHT) / (CGFloat)(F_BOTTOM - F_RIGHT));
  if (i <= F_LEFT) return lerp(bl, tl, (i - F_BOTTOM) / (CGFloat)(F_LEFT - F_BOTTOM));
  return lerp(tl, tr, (i - F_LEFT) / (CGFloat)(F_COUNT - F_LEFT));
}

// The stand strip runs round the inside of the opening from the middle of the
// screen side, away team's (left) half first.
CGPoint standLed(int i) {
  CGRect r = CGRectInset(OPENING, 9, 9);
  CGFloat w = r.size.width, h = r.size.height, d = (i + 0.5) / STAND * 2 * (w + h);
  CGFloat x = r.origin.x, y = r.origin.y;
  if (d < w / 2) return {x + w / 2 - d, y};
  if ((d -= w / 2) < h) return {x, y + d};
  if ((d -= h) < w) return {x + d, y + h};
  if ((d -= w) < h) return {x + w, y + h - d};
  return {x + w - (d - h), y};
}

// LEDs look far brighter to the eye than their duty cycle suggests.
CGFloat glow(uint8_t v) { return pow(v / 255.0, 0.32); }

void drawLeds(CGContextRef c, const sim::Led* px, int n, CGPoint (*at)(int), CGFloat core, CGFloat halo) {
  CGContextSaveGState(c);
  CGContextSetBlendMode(c, kCGBlendModeScreen);
  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  for (int i = 0; i < n; i++) {
    if (!(px[i].r | px[i].g | px[i].b)) continue;
    CGPoint p = at(i);
    CGFloat r = glow(px[i].r), g = glow(px[i].g), b = glow(px[i].b);
    CGFloat cols[] = {r, g, b, 0.38 * MAX(r, MAX(g, b)), r, g, b, 0};
    CGFloat loc[] = {0, 1};
    CGGradientRef gr = CGGradientCreateWithColorComponents(cs, cols, loc, 2);
    CGContextDrawRadialGradient(c, gr, p, 0, p, halo, 0);
    CGGradientRelease(gr);
  }
  CGContextSetBlendMode(c, kCGBlendModeNormal);
  for (int i = 0; i < n; i++) {
    CGPoint p = at(i);
    CGContextSetRGBFillColor(c, MAX(0.16, glow(px[i].r)), MAX(0.16, glow(px[i].g)), MAX(0.16, glow(px[i].b)), 1);
    CGContextFillEllipseInRect(c, CGRectMake(p.x - core, p.y - core, 2 * core, 2 * core));
  }
  CGColorSpaceRelease(cs);
  CGContextRestoreGState(c);
}

void roundRect(CGRect r, CGFloat rad, NSColor* fill) {
  [fill setFill];
  [[NSBezierPath bezierPathWithRoundedRect:r xRadius:rad yRadius:rad] fill];
}

void drawField(CGContextRef c) {
  roundRect(OPENING, 3, [NSColor colorWithSRGBRed:0.07 green:0.10 blue:0.07 alpha:1]);
  [[NSColor colorWithSRGBRed:0.12 green:0.27 blue:0.11 alpha:1] setFill];
  NSRectFill(FIELD);
  const CGFloat yard = FIELD.size.width / 120, x0 = FIELD.origin.x, y0 = FIELD.origin.y, h = FIELD.size.height;
  [[NSColor colorWithSRGBRed:0.42 green:0.08 blue:0.11 alpha:1] setFill];
  NSRectFill(CGRectMake(x0, y0, 10 * yard, h));
  NSRectFill(CGRectMake(x0 + 110 * yard, y0, 10 * yard, h));
  [[NSColor colorWithSRGBRed:0.62 green:0.68 blue:0.60 alpha:1] setFill];
  for (int y = 10; y <= 110; y += 5) NSRectFill(CGRectMake(x0 + y * yard - 0.6, y0, 1.2, h));
  for (int y = 11; y < 110; y++)
    for (CGFloat f : {0.38, 0.62}) NSRectFill(CGRectMake(x0 + y * yard - 0.4, y0 + h * f - 2, 0.8, 4));
  NSDictionary* a = @{NSFontAttributeName : [NSFont boldSystemFontOfSize:15],
                      NSForegroundColorAttributeName : [NSColor colorWithSRGBRed:0.62 green:0.68 blue:0.60 alpha:1]};
  for (int y = 20; y <= 100; y += 10) {
    NSString* s = [NSString stringWithFormat:@"%d", y <= 60 ? y - 10 : 110 - y];
    NSSize z = [s sizeWithAttributes:a];
    for (CGFloat f : {0.16, 0.84})
      [s drawAtPoint:NSMakePoint(x0 + y * yard - z.width / 2, y0 + h * f - z.height / 2) withAttributes:a];
  }
  [[NSColor colorWithSRGBRed:0.95 green:0.83 blue:0.1 alpha:1] setFill];
  for (CGFloat x : {x0 - 1.5, x0 + 120 * yard - 1.5}) NSRectFill(CGRectMake(x, y0 + h / 2 - 16, 3, 32));
  (void)c;
}
}  // namespace

@interface SimView : NSView
@property BOOL turned;  // the unit turned round on the desk
@end

@implementation SimView {
  uint32_t _px[sim::W * sim::H];
  BOOL _touching;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

- (NSAffineTransform*)unitTransform {
  CGFloat k = MIN(self.bounds.size.width / VW, self.bounds.size.height / VH);
  NSAffineTransform* t = [NSAffineTransform transform];
  [t translateXBy:(self.bounds.size.width - VW * k) / 2 yBy:(self.bounds.size.height - VH * k) / 2];
  [t scaleBy:k];
  if (self.turned) {
    [t translateXBy:VW yBy:VH];
    [t rotateByDegrees:180];
  }
  return t;
}

- (void)drawRect:(NSRect)dirty {
  [[NSColor colorWithSRGBRed:0.13 green:0.13 blue:0.15 alpha:1] setFill];
  NSRectFill(self.bounds);
  CGContextRef c = NSGraphicsContext.currentContext.CGContext;
  [[self unitTransform] concat];

  NSColor* metal = [NSColor colorWithSRGBRed:0.45 green:0.45 blue:0.46 alpha:1];
  roundRect(SCREENBOX, 4, metal);
  roundRect(BODY, 4, metal);
  roundRect(CGRectInset(GLASS, -6, -6), 3, NSColor.blackColor);

  // The screen's own pixels, upside down for this flipped view.
  sim::copyScreen(_px);
  CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef bmp = CGBitmapContextCreate(_px, sim::W, sim::H, 8, sim::W * 4, cs, kCGImageAlphaNoneSkipLast);
  CGImageRef img = CGBitmapContextCreateImage(bmp);
  CGContextSaveGState(c);
  CGContextTranslateCTM(c, GLASS.origin.x, CGRectGetMaxY(GLASS));
  CGContextScaleCTM(c, 1, -1);
  CGContextSetInterpolationQuality(c, kCGInterpolationMedium);
  CGContextDrawImage(c, CGRectMake(0, 0, sim::W, sim::H), img);
  CGContextRestoreGState(c);
  CGImageRelease(img);
  CGContextRelease(bmp);
  CGColorSpaceRelease(cs);
  // Backlight: dim, but still readable, unless it's off.
  uint8_t bl = sim::backlight();
  CGContextSetRGBFillColor(c, 0, 0, 0, bl ? 1 - pow(bl / 255.0, 0.45) : 1);
  CGContextFillRect(c, GLASS);

  drawField(c);
  sim::Led px[256];
  int n = sim::copyStrip(25, px, 256);
  CGContextSaveGState(c);
  CGContextClipToRect(c, OPENING);
  drawLeds(c, px, MIN(n, STAND), standLed, 2.2, 34);
  n = sim::copyStrip(32, px, 256);
  drawLeds(c, px, MIN(n, F_COUNT), fieldLed, 3, 20);
  CGContextRestoreGState(c);
}

- (BOOL)glassPoint:(NSEvent*)e to:(CGPoint*)out {
  NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
  NSAffineTransform* t = [self unitTransform];
  [t invert];
  p = [t transformPoint:p];
  *out = CGPointMake(p.x - GLASS.origin.x, p.y - GLASS.origin.y);
  return CGRectContainsPoint(GLASS, p);
}
- (void)mouseDown:(NSEvent*)e {
  CGPoint p;
  if (![self glassPoint:e to:&p]) return;
  _touching = YES;
  sim::touchDown(p.x, p.y);
}
- (void)mouseDragged:(NSEvent*)e {
  CGPoint p;
  if (!_touching) return;
  if ([self glassPoint:e to:&p]) sim::touchDown(p.x, p.y);
}
- (void)mouseUp:(NSEvent*)e {
  _touching = NO;
  sim::touchUp();
}
// A click at a point on the glass, sent as real mouse events (for test scripts).
- (void)click:(NSEventType)type x:(int)x y:(int)y {
  NSPoint p = [[self unitTransform] transformPoint:NSMakePoint(GLASS.origin.x + x + 0.5, GLASS.origin.y + y + 0.5)];
  [self.window sendEvent:[NSEvent mouseEventWithType:type
                                            location:[self convertPoint:p toView:nil]
                                       modifierFlags:0
                                           timestamp:NSProcessInfo.processInfo.systemUptime
                                        windowNumber:self.window.windowNumber
                                             context:nil
                                         eventNumber:0
                                          clickCount:1
                                            pressure:1]];
}
- (BOOL)savePicture:(NSString*)path {
  NSBitmapImageRep* r = [self bitmapImageRepForCachingDisplayInRect:self.bounds];
  [self cacheDisplayInRect:self.bounds toBitmapImageRep:r];
  return [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
}
@end

@interface AppDelegate : NSObject <NSApplicationDelegate>
@property(strong) NSWindow* window;
@property(strong) SimView* view;
@end

@implementation AppDelegate
- (void)openWindow {
  NSRect screen = NSScreen.mainScreen.visibleFrame;
  CGFloat k = MIN(1.25, MIN(screen.size.height * 0.94 / (VH + 28), screen.size.width * 0.94 / VW));
  self.window = [[NSWindow alloc]
      initWithContentRect:NSMakeRect(0, 0, VW * k, VH * k)
                styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                          NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                  backing:NSBackingStoreBuffered
                    defer:NO];
  self.window.releasedWhenClosed = NO;
  self.window.title = @"Stadium display simulator";
  self.window.contentAspectRatio = NSMakeSize(VW, VH);
  self.window.contentMinSize = NSMakeSize(VW / 2, VH / 2);
  self.view = [[SimView alloc] initWithFrame:NSMakeRect(0, 0, VW * k, VH * k)];
  self.window.contentView = self.view;
  [self.window center];
  [self.window makeKeyAndOrderFront:nil];
  if (!getenv("SIM_BACKGROUND")) [NSApp activateIgnoringOtherApps:YES];
  NSTimer* t = [NSTimer timerWithTimeInterval:1 / 30.0 repeats:YES block:^(NSTimer*) { self.view.needsDisplay = YES; }];
  [NSRunLoop.mainRunLoop addTimer:t forMode:NSRunLoopCommonModes];
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)a { return YES; }
- (void)restart:(id)s { sim::restart(); }
- (void)toggleWifi:(NSMenuItem*)i {
  sim::setWifi(!sim::wifiOn());
  i.state = sim::wifiOn() ? NSControlStateValueOn : NSControlStateValueOff;
}
- (void)turn:(NSMenuItem*)i {
  self.view.turned = !self.view.turned;
  i.state = self.view.turned ? NSControlStateValueOn : NSControlStateValueOff;
}
- (void)reset:(id)s {
  NSAlert* a = [NSAlert new];
  a.messageText = @"Start again as a new display?";
  a.informativeText = @"This erases the simulator's saved teams, games and settings. It doesn't touch a real display.";
  [a addButtonWithTitle:@"Erase and restart"];
  [a addButtonWithTitle:@"Cancel"];
  if ([a runModal] != NSAlertFirstButtonReturn) return;
  sim::eraseData();
  sim::restart();
}
- (void)picture:(id)s {
  NSSavePanel* p = [NSSavePanel savePanel];
  p.nameFieldStringValue = @"stadium-display.png";
  if ([p runModal] == NSModalResponseOK) [self.view savePicture:p.URL.path];
}
@end

static void addMenus(AppDelegate* d) {
  NSMenu* bar = [NSMenu new];
  auto menu = [&](NSString* title) {
    NSMenuItem* top = [NSMenuItem new];
    NSMenu* m = [[NSMenu alloc] initWithTitle:title];
    top.submenu = m;
    [bar addItem:top];
    return m;
  };
  NSMenu* app = menu(@"Simulator");
  [app addItemWithTitle:@"Quit Simulator" action:@selector(terminate:) keyEquivalent:@"q"];
  NSMenu* unit = menu(@"Display");
  auto add = [&](NSString* t, SEL s, NSString* key) {
    NSMenuItem* i = [unit addItemWithTitle:t action:s keyEquivalent:key];
    i.target = d;
    return i;
  };
  add(@"Restart (unplug and plug back in)", @selector(restart:), @"r");
  add(@"Wi-Fi router on", @selector(toggleWifi:), @"").state = NSControlStateValueOn;
  add(@"Turned round on the desk", @selector(turn:), @"");
  add(@"Save a picture…", @selector(picture:), @"s");
  [unit addItem:[NSMenuItem separatorItem]];
  add(@"Start again as a new display…", @selector(reset:), @"");
  NSApp.mainMenu = bar;
}

static void* firmware(void*) {
  setup();
  for (;;) loop();
}

// Lines typed in the terminal. "touch x y", "picture file.png", "wifi on|off",
// "turn" and "restart" are for the simulator; the rest goes to the firmware's serial console.
static void* terminal(void* view) {
  SimView* v = (__bridge SimView*)view;
  std::string l;
  while (std::getline(std::cin, l)) {
    __block int x, y;
    if (sscanf(l.c_str(), "touch %d %d", &x, &y) == 2) {
      dispatch_sync(dispatch_get_main_queue(), ^{ [v click:NSEventTypeLeftMouseDown x:x y:y]; });
      usleep(20000);
      dispatch_sync(dispatch_get_main_queue(), ^{ [v click:NSEventTypeLeftMouseUp x:x y:y]; });
    } else if (l.rfind("picture ", 0) == 0) {
      NSString* p = @(l.c_str() + 8);
      dispatch_sync(dispatch_get_main_queue(), ^{ [v savePicture:p]; });
    } else if (l == "restart") {
      dispatch_sync(dispatch_get_main_queue(), ^{ sim::restart(); });
    } else if (l == "turn") {
      dispatch_sync(dispatch_get_main_queue(), ^{ v.turned = !v.turned; });
    } else if (l == "wifi on" || l == "wifi off") {
      sim::setWifi(l == "wifi on");
    } else {
      sim::serialInput(l);
    }
  }
  return nullptr;
}

int main(int argc, char** argv) {
  @autoreleasepool {
    sim::initData(argc > 1 ? argv[1] : SIM_DATA);
    NSApplication* app = NSApplication.sharedApplication;
    app.activationPolicy = NSApplicationActivationPolicyRegular;
    AppDelegate* d = [AppDelegate new];
    app.delegate = d;
    addMenus(d);
    [app finishLaunching];
    [d openWindow];
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 8 << 20);
    pthread_t t;
    pthread_create(&t, &a, firmware, nullptr);
    pthread_create(&t, &a, terminal, (__bridge void*)d.view);
    [app run];
  }
}
