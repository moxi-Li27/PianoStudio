#pragma once

#include "plugins/instrument_plugin.h"

#include <string>
#include <vector>

namespace piano {

// Scans standard Windows CLAP directories and user-specified custom directories
// for *.clap instrument plugins (LoadLibraryW -> clap_entry -> factory -> FreeLibrary).
class ClapScanner {
public:
    // Returns default Windows CLAP search paths (%CommonProgramFiles%\CLAP, %LOCALAPPDATA%\Programs\Common\CLAP)
    static std::vector<std::wstring> defaultSearchPaths();

    // Scan a single .clap binary file (returns all instrument descriptors inside the bundle)
    static std::vector<PluginDescriptor> scanFile(const std::wstring& clapPath, std::wstring* outError = nullptr);

    // Scan all directories recursively for *.clap binaries
    static std::vector<PluginDescriptor> scanDirectories(const std::vector<std::wstring>& directories);
};

} // namespace piano
