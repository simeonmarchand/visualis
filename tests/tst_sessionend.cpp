#include "ui/sessionend.h"

#include <QtTest>

#import <CoreServices/CoreServices.h>
#import <Foundation/Foundation.h>

// Handles the quit event as AppKit does, and reads the reason for it during the handling.
@interface QuitHandler : NSObject
@property(nonatomic) BOOL endingSession;
- (void)handleQuit:(NSAppleEventDescriptor *)event withReplyEvent:(NSAppleEventDescriptor *)reply;
@end
@implementation QuitHandler
- (void)handleQuit:(NSAppleEventDescriptor *)event withReplyEvent:(NSAppleEventDescriptor *)reply
{
    Q_UNUSED(event);
    Q_UNUSED(reply);
    self.endingSession = systemIsEndingSession();
}
@end

// Tests that the app can tell a logout, restart or shutdown from any other quit (#580). It sends quit
// events to this process's own handler, so nothing quits. It can't show which reason macOS itself sends.
class SessionEndTest : public QObject
{
    Q_OBJECT

private:
    static bool endingFor(OSType reason, bool asAttribute)
    {
        @autoreleasepool {
            NSAppleEventDescriptor *event =
                [NSAppleEventDescriptor appleEventWithEventClass:kCoreEventClass
                                                         eventID:kAEQuitApplication
                                                targetDescriptor:[NSAppleEventDescriptor currentProcessDescriptor]
                                                        returnID:kAutoGenerateReturnID
                                                   transactionID:kAnyTransactionID];
            if (reason) {
                NSAppleEventDescriptor *why = [NSAppleEventDescriptor descriptorWithEnumCode:reason];
                if (asAttribute)
                    [event setAttributeDescriptor:why forKeyword:kAEQuitReason];
                else
                    [event setParamDescriptor:why forKeyword:kAEQuitReason];
            }
            NSAppleEventManager *manager = [NSAppleEventManager sharedAppleEventManager];
            QuitHandler *handler = [[QuitHandler alloc] init];
            [manager setEventHandler:handler andSelector:@selector(handleQuit:withReplyEvent:)
                       forEventClass:kCoreEventClass andEventID:kAEQuitApplication];
            AppleEvent reply = {typeNull, nullptr};
            const OSErr error = [manager dispatchRawAppleEvent:event.aeDesc withRawReply:&reply handlerRefCon:&reply];
            [manager removeEventHandlerForEventClass:kCoreEventClass andEventID:kAEQuitApplication];
            if (error != noErr)
                qFatal("the quit event wasn't handled: %d", int(error));
            return handler.endingSession;
        }
    }

private slots:
    void theReasonToQuitSaysIfTheSessionIsEnding_data()
    {
        QTest::addColumn<quint32>("reason");
        QTest::addColumn<bool>("ending");
        QTest::newRow("log out") << quint32(kAELogOut) << true;
        QTest::newRow("log out now") << quint32(kAEReallyLogOut) << true;
        QTest::newRow("restart") << quint32(kAERestart) << true;
        QTest::newRow("restart, with its dialog") << quint32(kAEShowRestartDialog) << true;
        QTest::newRow("shut down") << quint32(kAEShutDown) << true;
        QTest::newRow("shut down, with its dialog") << quint32(kAEShowShutdownDialog) << true;
        QTest::newRow("quit all") << quint32(kAEQuitAll) << false;
        QTest::newRow("no reason, as from the Dock") << quint32(0) << false;
    }
    void theReasonToQuitSaysIfTheSessionIsEnding()
    {
        QFETCH(quint32, reason);
        QFETCH(bool, ending);
        QCOMPARE(endingFor(reason, true), ending);
        QCOMPARE(endingFor(reason, false), ending);
    }

    void withNoQuitEventTheSessionIsntEnding() { QVERIFY(!systemIsEndingSession()); }
};

QTEST_MAIN(SessionEndTest)
#include "tst_sessionend.moc"
