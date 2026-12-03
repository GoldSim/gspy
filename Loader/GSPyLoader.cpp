// GSPyLoader.cpp - the gspy.dll that GoldSim's External element calls.
//
// Why a loader: the bridge (gspy_core.dll) links python3XX.dll, and Windows resolves that import
// when the DLL is loaded - before any GSPy code runs - by searching the application folder,
// system folders and PATH. A Python bundled with a model (e.g. "python_path": "../../python_runtime")
// is in none of those, so without this loader the bridge only loads on PCs that have Python on PATH.
//
// This DLL has no Python dependency. On the first call it:
//   1. finds its configuration: <this DLL's name>.json, else gspy.json, in this DLL's folder;
//   2. reads python_path (relative paths are resolved against this DLL's folder);
//   3. adds that folder to the DLL search path and loads gspy_core.dll (or "core_dll" from the
//      JSON) from this DLL's folder, then restores the search path;
//   4. hands the configuration path to the core and forwards every GSPy() call to it.
// Errors are reported to GoldSim as a message (status -1).

#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <string>
#include "../json.hpp"

using json = nlohmann::json;
namespace fs = std::filesystem;

typedef void (*GSPyFunc)(int, int*, double*, double*);
typedef void (*SetConfigFunc)(const char*);

static GSPyFunc g_core = nullptr;

// Message buffer for GoldSim: a page outside this DLL's image (see GSPy_Error.cpp for why).
static char* ErrorBuffer() {
    static char* buffer = static_cast<char*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    static char fallback[1024];
    return buffer ? buffer : fallback;
}

static fs::path ThisModulePath() {
    HMODULE hm = NULL;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ThisModulePath), &hm);
    wchar_t buf[MAX_PATH * 4] = { 0 };
    GetModuleFileNameW(hm, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    return fs::path(buf);
}

static void Fail(const std::string& message, int* status, double* outargs) {
    char* buffer = ErrorBuffer();
    strncpy_s(buffer, 1024, ("GSPy loader: " + message).c_str(), _TRUNCATE);
    if (outargs != nullptr) {
        const char* p = buffer;
        memcpy(&outargs[0], &p, sizeof(const char*));
    }
    *status = -1;  // XF_FAILURE_WITH_MSG: GoldSim shows the string outargs[0] points to
}

static bool LoadCore(std::string& error) {
    const fs::path self = ThisModulePath();
    const fs::path dir = self.parent_path();

    fs::path config = dir / (self.stem().wstring() + L".json");
    std::error_code ec;
    if (!fs::exists(config, ec)) {
        config = dir / L"gspy.json";
    }
    if (!fs::exists(config, ec)) {
        error = "no configuration file: expected " + (dir / (self.stem().wstring() + L".json")).string() +
                " or " + config.string();
        return false;
    }

    json cfg;
    try {
        std::ifstream f(config);
        cfg = json::parse(f);
    }
    catch (const std::exception& e) {
        error = "could not read " + config.string() + ": " + e.what();
        return false;
    }
    if (!cfg.contains("python_path") || !cfg["python_path"].is_string()) {
        error = "'python_path' is missing from " + config.string();
        return false;
    }

    fs::path python_home = fs::u8path(cfg["python_path"].get<std::string>());
    if (python_home.is_relative()) {
        python_home = dir / python_home;
    }
    python_home = fs::weakly_canonical(python_home, ec);
    if (!fs::is_directory(python_home, ec)) {
        error = "python_path folder not found: " + python_home.string() + " (set in " + config.string() + ")";
        return false;
    }

    std::string core_name = "gspy_core.dll";
    if (cfg.contains("core_dll") && cfg["core_dll"].is_string()) {
        core_name = cfg["core_dll"].get<std::string>();
    }
    const fs::path core = dir / fs::u8path(core_name);
    if (!fs::exists(core, ec)) {
        error = "bridge DLL not found: " + core.string();
        return false;
    }

    // Let Windows find python3XX.dll (and the runtime DLLs beside it) in python_home while the
    // core and its imports load; restore the default search path afterwards.
    SetDllDirectoryW(python_home.c_str());
    HMODULE hCore = LoadLibraryExW(core.c_str(), NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    const DWORD loadError = GetLastError();
    SetDllDirectoryW(NULL);
    if (hCore == NULL) {
        error = "could not load " + core.string() + " (Windows error " + std::to_string(loadError) + ")";
        if (loadError == ERROR_MOD_NOT_FOUND) {
            error += ": a DLL it needs is missing. Check that python_path (" + python_home.string() +
                     ") is a 64-bit Python of the version this GSPy build targets.";
        }
        return false;
    }

    auto setConfig = reinterpret_cast<SetConfigFunc>(GetProcAddress(hCore, "GSPy_SetConfigPath"));
    auto func = reinterpret_cast<GSPyFunc>(GetProcAddress(hCore, "GSPy"));
    if (func == nullptr) {
        error = core.string() + " does not export GSPy";
        return false;
    }
    if (setConfig != nullptr) {
        setConfig(config.string().c_str());
    }
    g_core = func;
    return true;
}

extern "C" void GSPy(int methodID, int* status, double* inargs, double* outargs)
{
    if (g_core == nullptr) {
        std::string error;
        try {
            if (!LoadCore(error)) {
                Fail(error, status, outargs);
                return;
            }
        }
        catch (const std::exception& e) {
            Fail(std::string("unexpected error: ") + e.what(), status, outargs);
            return;
        }
    }
    g_core(methodID, status, inargs, outargs);
}
