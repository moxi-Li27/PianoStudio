#include "plugins/clap/clap_scanner.h"
#include "song_utils.h"

#include <clap/clap.h>

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <set>

namespace piano {

namespace {

bool featureListIndicatesInstrument(const char* const* features) {
    if (!features) return false;
    bool hasInstrument = false;
    for (size_t i = 0; features[i] != nullptr; ++i) {
        const char* f = features[i];
        if (std::strcmp(f, CLAP_PLUGIN_FEATURE_INSTRUMENT) == 0 ||
            std::strcmp(f, CLAP_PLUGIN_FEATURE_SYNTHESIZER) == 0 ||
            std::strcmp(f, CLAP_PLUGIN_FEATURE_SAMPLER) == 0) {
            hasInstrument = true;
            break;
        }
    }
    return hasInstrument;
}

std::wstring getEnvWide(const wchar_t* name) {
    DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return {};
    std::wstring val(needed, L'\0');
    DWORD got = GetEnvironmentVariableW(name, val.data(), needed);
    if (got > 0 && got < needed) val.resize(got);
    else val.clear();
    return val;
}

} // namespace

std::vector<std::wstring> ClapScanner::defaultSearchPaths() {
    std::vector<std::wstring> dirs;
    std::wstring commonFiles = getEnvWide(L"CommonProgramFiles");
    if (!commonFiles.empty()) {
        dirs.push_back((std::filesystem::path(commonFiles) / L"CLAP").wstring());
    }
    std::wstring localAppData = getEnvWide(L"LOCALAPPDATA");
    if (!localAppData.empty()) {
        dirs.push_back((std::filesystem::path(localAppData) / L"Programs" / L"Common" / L"CLAP").wstring());
    }
    return dirs;
}

std::vector<PluginDescriptor> ClapScanner::scanFile(const std::wstring& clapPath, std::wstring* outError) {
    std::vector<PluginDescriptor> results;
    if (clapPath.empty()) return results;

    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(clapPath), ec)) {
        if (outError) *outError = L"CLAP 插件文件不存在";
        return results;
    }

    // Use LOAD_WITH_ALTERED_SEARCH_PATH so plugin sibling DLLs resolve cleanly
    HMODULE hMod = LoadLibraryExW(clapPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!hMod) {
        hMod = LoadLibraryW(clapPath.c_str());
    }
    if (!hMod) {
        if (outError) *outError = L"无法加载 CLAP 动态库 (LoadLibraryW 失败)";
        return results;
    }

    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*>(
        GetProcAddress(hMod, "clap_entry"));
    if (!entry || !entry->init || !entry->get_factory) {
        if (outError) *outError = L"文件未导出有效的 clap_entry 入口";
        FreeLibrary(hMod);
        return results;
    }

    if (!clap_version_is_compatible(entry->clap_version)) {
        if (outError) *outError = L"CLAP 插件版本不兼容";
        FreeLibrary(hMod);
        return results;
    }

    std::string utf8Path = wideToUtf8(clapPath);
    if (!entry->init(utf8Path.c_str())) {
        if (outError) *outError = L"CLAP 插件入口 init() 返回失败";
        FreeLibrary(hMod);
        return results;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*>(
        entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    if (factory && factory->get_plugin_count && factory->get_plugin_descriptor) {
        uint32_t count = factory->get_plugin_count(factory);
        for (uint32_t i = 0; i < count; ++i) {
            const clap_plugin_descriptor_t* desc = factory->get_plugin_descriptor(factory, i);
            if (!desc || !desc->id || !desc->name) continue;
            if (!featureListIndicatesInstrument(desc->features)) continue;

            PluginDescriptor pd{};
            pd.format = PluginFormat::Clap;
            pd.id = desc->id;
            pd.name = utf8ToWide(desc->name);
            pd.vendor = desc->vendor ? utf8ToWide(desc->vendor) : L"未知厂商";
            pd.version = desc->version ? utf8ToWide(desc->version) : L"";
            pd.binaryPath = clapPath;
            pd.indexInBundle = i;
            pd.isInstrument = true;
            results.push_back(std::move(pd));
        }
    }

    if (entry->deinit) entry->deinit();
    FreeLibrary(hMod);
    return results;
}

std::vector<PluginDescriptor> ClapScanner::scanDirectories(const std::vector<std::wstring>& directories) {
    std::vector<PluginDescriptor> all;
    std::set<std::string> seenIds;
    std::set<std::wstring> seenFiles;

    for (const auto& dir : directories) {
        if (dir.empty()) continue;
        std::error_code ec;
        std::filesystem::path root(dir);
        if (!std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) continue;

        for (auto it = std::filesystem::recursive_directory_iterator(
                 root, std::filesystem::directory_options::skip_permission_denied, ec);
             !ec && it != std::filesystem::recursive_directory_iterator(); ++it) {
            if (!it->is_regular_file(ec)) continue;
            std::wstring ext = it->path().extension().wstring();
            for (auto& ch : ext) ch = towlower(ch);
            if (ext != L".clap") continue;

            std::wstring fullPath = it->path().wstring();
            if (!seenFiles.insert(fullPath).second) continue;

            auto found = scanFile(fullPath);
            for (auto& pd : found) {
                if (seenIds.insert(pd.id).second) {
                    all.push_back(std::move(pd));
                }
            }
        }
    }

    std::sort(all.begin(), all.end(), [](const PluginDescriptor& a, const PluginDescriptor& b) {
        return a.name < b.name;
    });
    return all;
}

} // namespace piano
