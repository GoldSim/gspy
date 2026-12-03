#include "ConfigManager.h"
#include <Windows.h>
#include <fstream>
#include "json.hpp"

using json = nlohmann::json;

static std::string get_base_path_without_extension() {
    char path[MAX_PATH] = { 0 };
    HMODULE hm = NULL;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCSTR>(&GetConfigFilename), &hm) == 0)
    {
        return "";
    }
    if (GetModuleFileNameA(hm, path, sizeof(path)) == 0)
    {
        return "";
    }
    std::string base_path(path);
    size_t dot_pos = base_path.find_last_of(".");
    if (dot_pos != std::string::npos) {
        return base_path.substr(0, dot_pos);
    }
    return base_path;
}

std::string GetBaseDirectory() {
    std::string base_path = get_base_path_without_extension();
    size_t last_slash = base_path.find_last_of("\\/");
    if (last_slash != std::string::npos) {
        return base_path.substr(0, last_slash);
    }
    return ".";
}

// Set by the gspy.dll loader (GSPy_SetConfigPath) so that the core DLL reads the JSON that
// belongs to the loader's name (e.g. MyCalc.dll -> MyCalc.json) rather than its own.
static std::string g_config_path_override;

void SetConfigFilenameOverride(const std::string& path) {
    g_config_path_override = path;
}

std::string GetConfigFilename() {
    if (!g_config_path_override.empty()) {
        return g_config_path_override;
    }
    std::string exact_json = get_base_path_without_extension() + ".json";
    std::ifstream f(exact_json);
    if (f.good()) {
        return exact_json;
    }
    // Fallback to gspy.json in the same directory
    std::string fallback_json = GetBaseDirectory() + "\\gspy.json";
    return fallback_json;
}

std::string GetLogFilename() {
    std::string config_path = GetConfigFilename();
    std::string default_name;

    // If config exists and specifies script_name, use it
    std::ifstream f(config_path);
    if (f.is_open()) {
        try {
            json data = json::parse(f);
            if (data.contains("script_name")) {
                std::string script_name = data["script_name"];
                return GetBaseDirectory() + "\\" + script_name + "_log.txt";
            }
        }
        catch (json::parse_error&) { /* Fall through to default */ }
    }

    // Default to gspy_log.txt in the same directory
    return GetBaseDirectory() + "\\gspy_log.txt";
}

int GetLogLevel() {
    std::string config_path = GetConfigFilename();
    std::ifstream f(config_path);
    
    // Default to ERROR level for production (minimal logging)
    int default_level = 0; // LOG_ERROR
    
    if (f.is_open()) {
        try {
            json data = json::parse(f);
            if (data.contains("log_level")) {
                int level = data["log_level"];
                // Validate the level is in valid range
                if (level >= 0 && level <= 3) {
                    return level;
                }
            }
        }
        catch (json::parse_error&) { /* Fall through to default */ }
    }
    return default_level;
}