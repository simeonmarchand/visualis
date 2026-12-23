#pragma once

// Whether the system is asking the app to quit because the user is logging out, restarting or shutting
// down. The macOS quit event contains the reason, so this is true only while Qt handles that event. It is
// always false on other systems.
bool systemIsEndingSession();
