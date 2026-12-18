// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_open.hpp"
#import <AppKit/AppKit.h>
#import <CoreServices/CoreServices.h>

// Visage owns the application delegate. Listen only for Finder document opens.
@interface ConsoleLabDocumentHandler : NSObject {
  @public
    std::function<void(std::filesystem::path)> openSession;
}
@end

@implementation ConsoleLabDocumentHandler
- (void)willLaunch:(NSNotification*)notification {
    (void)notification;
    [[NSAppleEventManager sharedAppleEventManager] setEventHandler:self
                                                      andSelector:@selector(openDocument:reply:)
                                                    forEventClass:kCoreEventClass
                                                       andEventID:kAEOpenDocuments];
}
- (void)openDocument:(NSAppleEventDescriptor*)event reply:(NSAppleEventDescriptor*)reply {
    (void)reply;
    NSAppleEventDescriptor* files = [event paramDescriptorForKeyword:keyDirectObject];
    NSURL* url = [files descriptorAtIndex:1].fileURLValue;
    if (url.isFileURL && url.fileSystemRepresentation && openSession)
        openSession(std::filesystem::path(url.fileSystemRepresentation));
}
@end

namespace lab::platform {
void setSessionOpenHandler(std::function<void(std::filesystem::path)> handler) {
    static ConsoleLabDocumentHandler* receiver = nil;
    if (handler) {
        receiver = [[ConsoleLabDocumentHandler alloc] init];
        receiver->openSession = std::move(handler);
        [[NSNotificationCenter defaultCenter] addObserver:receiver selector:@selector(willLaunch:)
                                                     name:NSApplicationWillFinishLaunchingNotification
                                                   object:nil];
    } else if (receiver) {
        [[NSNotificationCenter defaultCenter] removeObserver:receiver];
        [[NSAppleEventManager sharedAppleEventManager] removeEventHandlerForEventClass:kCoreEventClass
                                                                          andEventID:kAEOpenDocuments];
        receiver = nil;
    }
}
} // namespace lab::platform
