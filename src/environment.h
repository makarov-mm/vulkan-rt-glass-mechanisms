#pragma once
#include <vector>

#include "mechanism.h"
#include "mesh_builder.h"

// -----------------------------------------------------------------------------
//  The laboratory the mechanisms are shown in: a tiled room with ceiling
//  light panels, a bench carrying an optical breadboard (its top is the
//  world's y = 0, where the mechanisms stand), the bench lamp whose bulb is
//  the key light, and some glassware. Everything here is static.
// -----------------------------------------------------------------------------
[[nodiscard]] std::vector<Part> buildEnvironment(MeshBuilder& geometry);
