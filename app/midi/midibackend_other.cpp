#include "midibackend.h"

namespace {

// Visualis reads MIDI with CoreMIDI, so only macOS supports MIDI so far (plan 5.8).
class UnavailableMidiBackend : public MidiBackend
{
public:
    void start() override { emit unavailable(QStringLiteral("MIDI isn't available on this platform yet.")); }
    bool isSupported() const override { return false; }
};

} // namespace

std::unique_ptr<MidiBackend> createPlatformMidiBackend(const QString &)
{
    return std::make_unique<UnavailableMidiBackend>();
}
