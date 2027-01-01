#pragma once

#include <stdint.h>

// Draw one aquarium frame across the area below the dashboard status bar.
// Returns true when a new frame was drawn.
bool drawAquariumIdle();

// Select and prepare a different random aquarium background.
bool cycleAquariumBackground();

// The dashboard may have replaced the aquarium area while an overlay was open.
void invalidateAquariumDisplay();
