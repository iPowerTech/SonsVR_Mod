#pragma once

// Darkens the edge of the view while the player is moved without moving themselves, which many need to not feel sick.

#include "xr_math.h"

struct ID3D11DeviceContext;
struct ID3D11Resource;

namespace sonsvr::dark_edges {

// Render thread. Draws over the picture of one eye, `amount` goes from 0 to 1. The state of the context is left as it was.
void draw(ID3D11DeviceContext* context, ID3D11Resource* picture, const EyeView& eye, float amount);

} // namespace sonsvr::dark_edges
