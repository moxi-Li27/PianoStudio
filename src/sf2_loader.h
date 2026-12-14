#pragma once

#include "synth_engine.h"

#include <memory>
#include <string>

namespace piano {

// Parse a SoundFont 2 (.sf2) file from disk into an immutable Sf2Bank.
// Returns true on success; populates outError with a human-readable message on failure.
bool loadSf2BankFromFile(const std::wstring& filePath,
                         std::unique_ptr<Sf2Bank>& outBank,
                         std::wstring& outError);

} // namespace piano
