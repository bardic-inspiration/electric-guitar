// Running the engine or a single module over a buffer, for tests and tools.
#pragma once
#include <memory>
#include <string_view>
#include <vector>
#include "analysis.h"
#include "engine.h"

namespace gx {

// Feeds `in` (mono, or stereo as input channels 1 and 2) through the engine in blocks of `block`
// samples and returns the stereo output, `tailSeconds` longer than the input.
Audio render(Engine& e, const Audio& in, int block = 64, double tailSeconds = 0);

// A module on its own, driven the way the engine drives it. params: one value per parameter
// (empty = defaults). Output is stereo if the module is.
std::unique_ptr<Module> makeModule(std::string_view id);
Audio runModule(Module& m, const std::vector<float>& params, const Audio& in, double tailSeconds = 0, Shared* shared = nullptr);

// Values for a module preset, or its defaults when name is empty.
std::vector<float> presetValues(const Module& m, std::string_view name = {});

}  // namespace gx
