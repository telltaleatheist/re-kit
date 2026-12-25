#include "window/cef/over_mac.h"

#import <Cocoa/Cocoa.h>

namespace rekit::window {

void lay_over(void* window, bool grown, bool seen) {
  NSWindow* const w = ((__bridge NSView*)window).window;
  NSRect r = NSOffsetRect(w.contentLayoutRect, w.frame.origin.x, w.frame.origin.y);
  if (grown) r.origin.y += 1, r.size.height -= 1;
  else r.size.height = 1;
  for (NSWindow* over in w.childWindows) [over setFrame:r display:YES], over.alphaValue = seen ? 1 : .01;  // at 0 it may count as hidden, and draw nothing
}

}  // namespace rekit::window
