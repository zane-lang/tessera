/* A pugl backend for macOS whose view draws through a Metal layer. pugl's own
   stub backend makes a view without one, and its Vulkan backend needs the
   Vulkan headers. This file follows pugl's src/mac_vulkan.m and
   src/mac_stub.m, Copyright 2012-2026 David Robillard, under the ISC licence
   in licenses/pugl-COPYING.txt. */

#include "mac.h"
#include "stub.h"
#include "types.h"

#include <pugl/pugl.h>

#include "metal.h"

#import <AppKit/NSView.h>
#import <Foundation/NSGeometry.h>
#import <QuartzCore/CAMetalLayer.h>

@interface TesseraMetalView : NSView <CALayerDelegate>
@end

@implementation TesseraMetalView

- (BOOL)acceptsFirstMouse:(NSEvent *)event {
  (void)event;
  return YES;
}

- (id)initWithFrame:(NSRect)frame {
  self = [super initWithFrame:frame];
  if (self) {
    self.wantsLayer = YES;
    self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay;
  }
  return self;
}

- (CALayer *)makeBackingLayer {
  CAMetalLayer *layer = [CAMetalLayer layer];
  [layer setDelegate:self];
  return layer;
}

- (void)setFrameSize:(NSSize)size {
  [super setFrameSize:size];
  [(PuglWrapperView *)[self superview] setReshaped];
  self.layer.frame = self.bounds;
}

- (void)displayLayer:(CALayer *)layer {
  (void)layer;
  PuglWrapperView *wrapper = (PuglWrapperView *)[self superview];
  [wrapper dispatchBlank];
  [wrapper dispatchExpose:[self bounds] type:PUGL_DAMAGE];
  [wrapper dispatchExpose:[self bounds] type:PUGL_EXPOSE];
  [wrapper dispatchFlush];
}

@end

static PuglStatus create(PuglView *view) {
  NSRect frame = NSMakeRect(0, 0, view->lastConfigure.width, view->lastConfigure.height);
  TesseraMetalView *made = [[TesseraMetalView alloc] initWithFrame:frame];
  [made setAutoresizingMask:view->hints[PUGL_RESIZABLE] ? NSViewWidthSizable | NSViewHeightSizable : NSViewNotSizable];
  view->impl->drawView = made;
  return PUGL_SUCCESS;
}

static void destroy(PuglView *view) {
  /* The layer does not retain its delegate, and the GPU's surface may keep
     the layer longer than the view. */
  [view->impl->drawView.layer setDelegate:nil];
  [view->impl->drawView removeFromSuperview];
  [view->impl->drawView release];
  view->impl->drawView = nil;
}

const PuglBackend *tessera_metal_backend(void) {
  static const PuglBackend backend = {puglStubAttach, puglStubDetach, create,        destroy,
                                      puglStubEnter,  puglStubDamage, puglStubLeave, puglStubGetContext};
  return &backend;
}

void *tessera_metal_layer(const PuglView *view) { return view->impl->drawView.layer; }
