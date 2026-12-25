#pragma once

#include "live/livestate.h"

// What the audience sees of the live state. LiveMark and TestPattern both read it here, so they
// always agree.

// The cover as the audience output draws it. A logo with no file shows black.
visualis::LiveState::Cover audienceCover(const visualis::LiveState &live);

// Whether the audience output draws anything from the layers, ignoring any cover and the props. This must match
// SlideImage.
bool audienceDrawsLayers(const visualis::LiveState &live);

// Whether a prop (#376) draws on the audience output, ignoring any cover. This must match PropsLayer.
bool audienceDrawsProps(const visualis::LiveState &live);

// Whether any of the layer's boxes has text. An empty box draws nothing.
bool hasText(const visualis::Content &layer);
