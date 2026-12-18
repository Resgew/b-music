#import <AppKit/AppKit.h>

#include <string>
#include <vector>

@interface BMusicNativeMenuTarget : NSObject {
@public
    NSInteger chosen;
}
- (void)picked:(id)sender;
@end

@implementation BMusicNativeMenuTarget
- (void)picked:(id)sender {
    if ([sender isKindOfClass:[NSMenuItem class]]) {
        chosen = ((NSMenuItem*) sender).tag;
    }
}
@end

namespace SdlWindowMac {

    struct NativeMenuEntry {
        std::string text;
        bool enabled = true;
        bool separator = false;
        int actionId = 0;
        std::vector<NativeMenuEntry> children;
    };

    namespace {
        NSMenu* buildMenu(const std::vector<NativeMenuEntry>& entries, BMusicNativeMenuTarget* target) {
            NSMenu* menu = [[[NSMenu alloc] initWithTitle:@""] autorelease];
            menu.autoenablesItems = NO;
            for (const NativeMenuEntry& entry : entries) {
                if (entry.separator) {
                    [menu addItem:[NSMenuItem separatorItem]];
                    continue;
                }
                NSString* title = [NSString stringWithUTF8String:entry.text.c_str()];
                if (title == nil) {
                    title = @"";
                }
                NSMenuItem* item = [[[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""] autorelease];
                item.enabled = entry.enabled ? YES : NO;
                if (!entry.children.empty()) {
                    item.submenu = buildMenu(entry.children, target);
                } else {
                    item.tag = entry.actionId;
                    item.target = target;
                    item.action = @selector(picked:);
                }
                [menu addItem:item];
            }
            return menu;
        }
    }

    void setDockHidden(bool hide, void* nsWindow) {
        @autoreleasepool {
            if (NSApp == nil) {
                return;
            }
            NSWindow* win = (__bridge NSWindow*) nsWindow;
            if (hide) {
                [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
                if (win != nil) {
                    [win orderFrontRegardless];
                }
            } else {
                [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
                [NSApp activateIgnoringOtherApps:YES];
                if (win != nil) {
                    [win makeKeyAndOrderFront:nil];
                }
            }
        }
    }

    int popupMenu(const std::vector<NativeMenuEntry>& entries) {
        @autoreleasepool {
            if (entries.empty()) {
                return 0;
            }
            BMusicNativeMenuTarget* target = [[[BMusicNativeMenuTarget alloc] init] autorelease];
            target->chosen = 0;
            NSMenu* menu = buildMenu(entries, target);
            NSPoint loc = [NSEvent mouseLocation];
            [menu popUpMenuPositioningItem:nil atLocation:loc inView:nil];
            return (int) target->chosen;
        }
    }
}
