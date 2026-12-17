// crystal++ — PNG export through the Windows Imaging Component.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cx::platform {

// `pixels` is tightly packed RGBA8, bottom-up (as returned by glReadPixels).
// The image is flipped to top-down before encoding. Returns false with a
// message on failure.
bool SavePng(const std::wstring& path, int width, int height, const uint8_t* rgbaBottomUp, std::string* error);

// Encodes RGBA8 (top-down) into an in-memory PNG; used for clipboard copies and
// tests.
bool EncodePng(int width, int height, const uint8_t* rgbaTopDown, std::vector<uint8_t>& out, std::string* error);

}  // namespace cx::platform

