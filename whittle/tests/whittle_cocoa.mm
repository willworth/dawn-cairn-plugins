// Optional, post-install AU test. Use the same native view and events as a
// Cocoa host. No visible window, global events, audio device or DAW required.
#import <AppKit/AppKit.h>
#import <AudioUnit/AudioUnit.h>
#import <AudioUnit/AUCocoaUIView.h>
#include "Bank.h"
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

void check(OSStatus result, const char* name) {
    if (result != noErr) throw std::runtime_error(std::string(name) + " returned " + std::to_string(result));
}

void pump(double seconds) {
    [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

// JUCE stores the processor's binary state inside the native AU property list.
// A title change in the UI is insufficient if the host still saves the old sound.
std::string savedName(AudioUnit u) {
    CFPropertyListRef p = nullptr;
    UInt32 size = sizeof(p);
    check(AudioUnitGetProperty(u, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &p, &size), "Save");
    NSDictionary* dict = CFBridgingRelease(p);
    NSData* blob = dict[@"jucePluginState"];
    require(blob.length > 12, "Missing JUCE state");
    uint32_t length = 0;
    [blob getBytes:&length range:NSMakeRange(4,4)];
    require(length > 0 && length <= blob.length - 8, "Invalid XML size");
    NSData* xml = [blob subdataWithRange:NSMakeRange(8,length)];
    NSXMLDocument* doc = [[NSXMLDocument alloc] initWithData:xml options:0 error:nil];
    NSString* name = [doc.rootElement attributeForName:@"name"].stringValue;
    require(name.length > 0, "No saved patch title");
    return name.UTF8String;
}

id element(id item, NSString* role, NSString* title, int depth = 0) {
    if (depth > 12) return nil;
    if ([item respondsToSelector:@selector(accessibilityTitle)] &&
        [[item accessibilityTitle] isEqualToString:title] &&
        [[item accessibilityRole] isEqualToString:role]) return item;
    if ([item respondsToSelector:@selector(accessibilityChildren)])
        for (id child in [item accessibilityChildren])
            if (id hit = element(child, role, title, depth + 1)) return hit;
    return nil;
}

void expectTitle(NSView* v, const char* kind, const char* name) {
    NSString* text = [NSString stringWithFormat:@"%s, %s",kind,name];
    // The editor samples processor state on its own 30 Hz timer.
    for (int i = 0; i < 50; ++i) {
        if (element(v, NSAccessibilityPopUpButtonRole, text)) return;
        pump(.01);
    }
    throw std::runtime_error(std::string("Missing native menu title ") + text.UTF8String);
}

void expectButton(NSView* v, NSString* name, bool shown) {
    // A Studio toggle changes the tab list on the next timer tick. The exercise
    // title stays the same, so waiting for its title alone misses the update.
    for (int i = 0; i < 50; ++i) {
        if ((element(v, NSAccessibilityButtonRole, name) != nil) == shown) return;
        pump(.01);
    }
    throw std::runtime_error(std::string(shown ? "No button " : "Unexpected button ") + name.UTF8String);
}

void click(NSView* v, NSString* title, double seconds) {
    // Locate the button where the current layout advertises it to VoiceOver,
    // then send a real mouse event through the host view at that position.
    // The unattached NSView has no window to convert screen coordinates for us.
    auto panel = [element(v, NSAccessibilityGroupRole, @"Whittle") accessibilityFrame];
    auto button = [element(v, NSAccessibilityButtonRole, title) accessibilityFrame];
    require(!NSIsEmptyRect(panel) && !NSIsEmptyRect(button) && NSContainsRect(panel, button),
            std::string("Missing or clipped AU button ") + title.UTF8String);
    auto point = NSMakePoint((NSMidX(button) - NSMinX(panel)) * NSWidth(v.bounds) / NSWidth(panel),
                             (NSMidY(button) - NSMinY(panel)) * NSHeight(v.bounds) / NSHeight(panel));
    if (v.flipped) point.y = NSHeight(v.bounds) - point.y;
    const auto pos = [v convertPoint:point toView:nil];
    NSView* target = [v.superview hitTest:pos];
    require(target && (target == v || [target isDescendantOf:v]), "Click missed the native editor");
    auto event = [&](NSEventType type) {
        return [NSEvent mouseEventWithType:type location:pos modifierFlags:0
               timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:0
               context:nil eventNumber:11 clickCount:1 pressure:type == NSEventTypeLeftMouseDown ? 1. : 0.];
    };
    [target mouseDown:event(NSEventTypeLeftMouseDown)];
    pump(seconds);
    [target mouseUp:event(NSEventTypeLeftMouseUp)];
    pump(.012);
}

void exercise(AudioUnit u) {
    AudioUnitCocoaViewInfo info {};
    UInt32 size = sizeof(info);
    check(AudioUnitGetProperty(u, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0, &info, &size), "AU factory");
    NSString* className = CFBridgingRelease(info.mCocoaAUViewClass[0]);
    if (info.mCocoaAUViewBundleLocation) CFRelease(info.mCocoaAUViewBundleLocation);
    id<AUCocoaUIBase> factory = [[NSClassFromString(className) alloc] init];
    require(factory != nil, "Cocoa factory missing");
    NSView* v = [factory uiViewForAudioUnit:u withSize:NSMakeSize(1240,800)];
    require(v != nil, "No Cocoa view");
    NSView* host = [[NSView alloc] initWithFrame:v.frame];
    [host addSubview:v];
    pump(.2);
    const auto sounds = whittle::sounds();
    const auto& lessons = whittle::lessons();
    const auto song = savedName(u);
    require(song == sounds[0].name, "Wrong initial patch");
    expectTitle(v, "Sound", sounds[0].name);
    for (bool learning : {false,true}) {
        if (learning) {
            click(v, @"Learn", .08);
            expectTitle(v, "Exercise", lessons[0].title);
        }
        const int count = static_cast<int>(learning ? lessons.size() : sounds.size());
        for (int delta : {1,-1}) {
            for (int i = 1; i <= count; ++i) @autoreleasepool {
                NSString* title = learning ? (delta > 0 ? @"Next exercise" : @"Previous exercise")
                                           : (delta > 0 ? @"Next sound" : @"Previous sound");
                click(v, title, (i % 5 == 1) ? .16 : .012);
                const auto n = static_cast<size_t>((delta * i + count) % count);
                if (learning) {
                    expectTitle(v, "Exercise", lessons[n].title);
                    require(savedName(u) == song, "A lesson replaced the saved song");
                } else {
                    expectTitle(v, "Sound", sounds[n].name);
                    require(savedName(u) == sounds[n].name, "Wrong saved sound after arrow click");
                }
            }
        }
        std::cout << "PASS  AU Cocoa editor, " << 2 * count << (learning ? " exercise" : " sound")
                  << " changes, both arrows, accessible titles and saved state" << std::endl;
    }
    // Repeat the path through the lesson pane from a real host view. Only
    // selecting another exercise or stage should change the exercise title.
    click(v, @"Exercise 3, Paper Boat", .08);
    expectTitle(v, "Exercise", lessons[2].title);
    click(v, @"Exercise 2, Empty Bottle", .08);
    expectTitle(v, "Exercise", lessons[1].title);
    click(v, @"Stage 4, Layers", .08);
    const auto* layers = lessons[static_cast<size_t>(whittle::firstLesson(4))].title;
    expectTitle(v, "Exercise", layers);
    expectButton(v, @"Space", false);
    const auto section = [&](NSString* button) {
        click(v, button, .08);
        expectTitle(v, "Exercise", layers);
        require(savedName(u) == song, "A tutorial control replaced the saved song");
    };
    section(@"Brightness");
    section(@"Layers, new in this stage");
    section(@"Studio, all controls");
    expectButton(v, @"Space", true);
    section(@"Space");
    section(@"Studio, all controls");
    expectButton(v, @"Space", false);
    expectButton(v, @"Layers, new in this stage", true);
    click(v, @"Play", .08);
    expectTitle(v, "Sound", song.c_str());
    std::cout << "PASS  AU Cocoa lesson list, stage, sections, Studio and return to the original song" << std::endl;
    [v removeFromSuperview];
    pump(.1);
}
} // namespace

int main() {
    @autoreleasepool {
        try {
            NSString* tmp = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
            require([[NSFileManager defaultManager] createDirectoryAtPath:tmp withIntermediateDirectories:NO
                       attributes:@{NSFilePosixPermissions:@0700} error:nil] &&
                    setenv("WHITTLE_DATA_DIR", tmp.fileSystemRepresentation, 1) == 0, "No isolated data directory");
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
            AudioComponentDescription desc {kAudioUnitType_MusicDevice,'Whtl','WWrt',0,0};
            auto component = AudioComponentFindNext(nullptr, &desc);
            require(component != nullptr, "Whittle AU not registered");
            AudioUnit u = nullptr;
            check(AudioComponentInstanceNew(component, &u), "Instantiate");
            check(AudioUnitInitialize(u), "Initialise");
            @autoreleasepool { exercise(u); }
            check(AudioUnitUninitialize(u), "Uninitialise");
            check(AudioComponentInstanceDispose(u), "Dispose");
            [[NSFileManager defaultManager] removeItemAtPath:tmp error:nil];
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "FAIL  " << e.what() << std::endl;
            return 1;
        }
    }
}
