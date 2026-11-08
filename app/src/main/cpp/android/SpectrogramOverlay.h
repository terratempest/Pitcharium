// Note lines and labels drawn over the Pitch Spectrogram (orig 0x7B2E4, wrapper 0x7B974).
#pragma once

#include "Geometry.h"
#include "NoteTracker.h"
#include "VulkanRenderer.h"

namespace pm {

void addSpectrogramOverlay(GeometryBatch& batch, const SpectrogramPlacement& placement,
                           const NoteTracker& tracker);

}  // namespace pm
