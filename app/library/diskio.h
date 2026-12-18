#pragma once

// Throttles disk I/O on the calling thread so background workers (preflight, DeckWatch,
// missing-media search) don't compete at full rate with live video playback on the outputs
// (#502). On macOS this sets IOPOL_THROTTLE via setiopolicy_np for IOPOL_SCOPE_THREAD;
// elsewhere it is a no-op until those platforms are taken on (D1).
//
// Returns false if the OS refused; the worker still runs.
bool throttleThreadDiskIo();
