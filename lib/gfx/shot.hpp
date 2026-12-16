#pragma once

#include "../webgpu/gpu.hpp"

#include <webgpu/webgpu_cpp.h>

#include <string>
#include <vector>

// Shots: the presented image (the display copy, or the EFB when the game made none) to a PNG, also without a window,
// so a boot run can be checked against a reference (aurora_request_shot). The present encodes the copy into the
// frame's own command buffer and maps it once that buffer is submitted.
namespace aurora::gfx::shot {
// GX thread, at the end of a frame: the requests made so far, which go with that frame to its present.
std::vector<std::string> take_requests() noexcept;
// Render worker, on the final present of that frame: copies `source` for `requests`. True if it encoded one.
bool encode(const wgpu::CommandEncoder& encoder, const webgpu::TextureWithSampler& source,
            std::vector<std::string> requests) noexcept;
// Render worker, after the encoder above was submitted: maps the copy and writes the PNG when it lands.
void submitted() noexcept;
} // namespace aurora::gfx::shot
