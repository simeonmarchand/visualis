#include "ui/sessionend.h"

#import <CoreServices/CoreServices.h>
#import <Foundation/Foundation.h>

bool systemIsEndingSession()
{
    @autoreleasepool {
        NSAppleEventDescriptor *event = [[NSAppleEventManager sharedAppleEventManager] currentAppleEvent];
        if (event.eventClass != kCoreEventClass || event.eventID != kAEQuitApplication)
            return false;
        // AERegistry.h calls the reason a parameter, and AppleEvents.h calls it a property, so this reads both.
        NSAppleEventDescriptor *reason = [event attributeDescriptorForKeyword:kAEQuitReason];
        if (!reason)
            reason = [event paramDescriptorForKeyword:kAEQuitReason];
        switch (reason.typeCodeValue) {
        case kAELogOut:
        case kAEReallyLogOut:
        case kAERestart:
        case kAEShowRestartDialog:
        case kAEShutDown:
        case kAEShowShutdownDialog:
            return true;
        default:   // no reason, as from the Dock, or kAEQuitAll
            return false;
        }
    }
}
