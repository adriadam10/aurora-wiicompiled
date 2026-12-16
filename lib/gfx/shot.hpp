#pragma once

#include "../webgpu/gpu.hpp"

#include <webgpu/webgpu_cpp.h>

// Shots: the presented image (the display copy, or the EFB when the game made none) to a PNG, also without a window,
// so a boot run can be checked against a reference (aurora_request_shot). The present encodes the copy into the
// frame's own command buffer and maps it once that buffer is submitted.
namespace aurora::gfx::shot {
// Render worker, on the final present of a frame: copies `source` if a shot is pending. True if it encoded one.
bool encode(const wgpu::CommandEncoder& encoder, const webgpu::TextureWithSampler& source) noexcept;
// Render worker, after the encoder above was submitted: maps the copy and writes the PNG when it lands.
void submitted() noexcept;
} // namespace aurora::gfx::shot
