#include "midibackend.h"

namespace {

// MIDI is read with CoreMIDI, so only macOS has it so far (plan 5.8).
class UnavailableMidiBackend : public MidiBackend
{
public:
    void start() override { emit unavailable(QStringLiteral("MIDI isn't available on this platform yet.")); }
    void listenTo(const QStringList &) override {}
};

} // namespace

std::unique_ptr<MidiBackend> createPlatformMidiBackend()
{
    return std::make_unique<UnavailableMidiBackend>();
}
