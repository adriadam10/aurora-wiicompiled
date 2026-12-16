#include "shot.hpp"

#include "../logging.hpp"

#include <aurora/aurora.h>
#include <png.h>

#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace aurora::gfx::shot {
namespace {
Module Log("aurora::gfx::shot");

struct Copy {
  std::string path;
  wgpu::Buffer buffer;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t stride = 0;
  bool bgra = false;
};

std::mutex g_mutex;
std::vector<std::string> g_requests;   // any thread
std::vector<std::shared_ptr<Copy>> g_encoded;   // render worker: encoded, not yet submitted

// 8-bit formats only: an HDR or 10-bit surface would need its own conversion.
bool byte_order(wgpu::TextureFormat format, bool& bgra) {
  switch (format) {
  case wgpu::TextureFormat::RGBA8Unorm:
  case wgpu::TextureFormat::RGBA8UnormSrgb:
    bgra = false;
    return true;
  case wgpu::TextureFormat::BGRA8Unorm:
  case wgpu::TextureFormat::BGRA8UnormSrgb:
    bgra = true;
    return true;
  default:
    return false;
  }
}

void write_png(const Copy& copy, const uint8_t* data) {
  std::vector<uint8_t> rgb(static_cast<size_t>(copy.width) * copy.height * 3);
  for (uint32_t y = 0; y < copy.height; ++y) {
    const uint8_t* src = data + static_cast<size_t>(y) * copy.stride;
    uint8_t* dst = rgb.data() + static_cast<size_t>(y) * copy.width * 3;
    for (uint32_t x = 0; x < copy.width; ++x, src += 4, dst += 3) {
      dst[0] = src[copy.bgra ? 2 : 0];
      dst[1] = src[1];
      dst[2] = src[copy.bgra ? 0 : 2];
    }
  }
  png_image image{};
  image.version = PNG_IMAGE_VERSION;
  image.width = copy.width;
  image.height = copy.height;
  image.format = PNG_FORMAT_RGB;
  if (png_image_write_to_file(&image, copy.path.c_str(), 0, rgb.data(), 0, nullptr) == 0) {
    Log.warn("shot: cannot write {}: {}", copy.path, image.message);
    return;
  }
  Log.info("shot: wrote {} ({}x{})", copy.path, copy.width, copy.height);
}
} // namespace

std::vector<std::string> take_requests() noexcept {
  std::vector<std::string> requests;
  std::lock_guard lock{g_mutex};
  requests.swap(g_requests);
  return requests;
}

bool encode(const wgpu::CommandEncoder& encoder, const webgpu::TextureWithSampler& source,
            std::vector<std::string> requests) noexcept {
  if (requests.empty()) {
    return false;
  }
  bool bgra = false;
  if (!source.texture || !byte_order(source.format, bgra)) {
    for (const auto& path : requests) {
      Log.warn("shot: {} refused: no presented image, or format {} is not 8-bit RGBA/BGRA", path,
               static_cast<uint32_t>(source.format));
    }
    return false;
  }
  const uint32_t width = source.size.width;
  const uint32_t height = source.size.height;
  const uint32_t stride = (width * 4 + 255) & ~255u;   // bytesPerRow must be a multiple of 256
  const wgpu::BufferDescriptor descriptor{
      .label = "Shot readback",
      .usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst,
      .size = static_cast<uint64_t>(stride) * height,
  };
  auto buffer = webgpu::g_device.CreateBuffer(&descriptor);
  const wgpu::TexelCopyTextureInfo src{.texture = source.texture};
  const wgpu::TexelCopyBufferInfo dst{.layout = {.bytesPerRow = stride, .rowsPerImage = height}, .buffer = buffer};
  const wgpu::Extent3D extent{width, height, 1};
  encoder.CopyTextureToBuffer(&src, &dst, &extent);
  // Several requests for the same frame share the copy: each gets its own file.
  for (auto& path : requests) {
    auto copy = std::make_shared<Copy>(Copy{std::move(path), buffer, width, height, stride, bgra});
    g_encoded.push_back(std::move(copy));
  }
  return true;
}

void submitted() noexcept {
  if (g_encoded.empty()) {
    return;
  }
  std::vector<std::shared_ptr<Copy>> copies;
  copies.swap(g_encoded);
  // One map per buffer: the requests of a frame share it, so the first one writes them all.
  auto buffer = copies.front()->buffer;
  const uint64_t size = static_cast<uint64_t>(copies.front()->stride) * copies.front()->height;
  buffer.MapAsync(wgpu::MapMode::Read, 0, size, wgpu::CallbackMode::AllowSpontaneous,
                  [copies = std::move(copies), buffer, size](wgpu::MapAsyncStatus status, wgpu::StringView message) {
                    if (status != wgpu::MapAsyncStatus::Success) {
                      Log.warn("shot: mapping failed ({}): {} not written", std::string_view{message},
                               copies.front()->path);
                      return;
                    }
                    const auto* data = static_cast<const uint8_t*>(buffer.GetConstMappedRange(0, size));
                    for (const auto& copy : copies) {
                      write_png(*copy, data);
                    }
                    buffer.Unmap();
                  });
}
} // namespace aurora::gfx::shot

void aurora_request_shot(const char* path) {
  if (path == nullptr || *path == '\0') {
    return;
  }
  std::lock_guard lock{aurora::gfx::shot::g_mutex};
  aurora::gfx::shot::g_requests.emplace_back(path);
}
