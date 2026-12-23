#pragma once

#include "live/livestate.h"

// What the audience sees of the live state. The live mark (LiveMark) and the test patterns' question
// (TestPattern) both ask here, so they can't disagree.

// The cover as the audience output draws it. A logo with no file shows black.
visualis::LiveState::Cover audienceCover(const visualis::LiveState &live);

// Whether any of the layer's boxes has text. An empty box draws nothing.
bool hasText(const visualis::Content &layer);
