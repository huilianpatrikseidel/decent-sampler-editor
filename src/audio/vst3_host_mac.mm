#if defined(__APPLE__)

#import <Cocoa/Cocoa.h>

namespace dse::vst3_mac {

void* resolveParentNsView(void* parentWindowOrView) {
    if (!parentWindowOrView) return nullptr;
    @autoreleasepool {
#if __has_feature(objc_arc)
        id obj = (__bridge id)parentWindowOrView;
#else
        id obj = (id)parentWindowOrView;
#endif
        NSView* view = nil;
        if ([obj isKindOfClass:[NSWindow class]]) {
            view = [(NSWindow*)obj contentView];
        } else if ([obj isKindOfClass:[NSView class]]) {
            view = (NSView*)obj;
        }
        if (!view) return nullptr;
        view.wantsLayer = YES;
#if __has_feature(objc_arc)
        return (__bridge void*)view;
#else
        return (void*)view;
#endif
    }
}

} // namespace dse::vst3_mac

#endif // defined(__APPLE__)
