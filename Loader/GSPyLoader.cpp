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
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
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

// ---- Diagnosing a failed load ------------------------------------------------------------------
// Windows only says "module not found" (126) or "bad image" (193). To name the real problem, read
// which python3XX.dll the core imports and compare it with what python_path holds.

struct PeInfo {
    bool ok = false;
    WORD machine = 0;                  // IMAGE_FILE_MACHINE_AMD64, _I386, ...
    std::vector<std::string> imports;  // imported DLL names, lower case
};

static PeInfo ReadPe(const fs::path& file) {
    PeInfo info;
    std::ifstream f(file, std::ios::binary);
    std::vector<char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    auto at = [&](size_t off, size_t len) { return off + len <= data.size() ? data.data() + off : nullptr; };
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(at(0, sizeof(IMAGE_DOS_HEADER)));
    if (dos == nullptr || dos->e_magic != IMAGE_DOS_SIGNATURE) return info;
    const size_t nt_off = static_cast<size_t>(dos->e_lfanew);
    auto sig = reinterpret_cast<const DWORD*>(at(nt_off, 4));
    auto fh = reinterpret_cast<const IMAGE_FILE_HEADER*>(at(nt_off + 4, sizeof(IMAGE_FILE_HEADER)));
    if (sig == nullptr || *sig != IMAGE_NT_SIGNATURE || fh == nullptr) return info;
    info.ok = true;
    info.machine = fh->Machine;
    const size_t opt_off = nt_off + 4 + sizeof(IMAGE_FILE_HEADER);
    auto magic = reinterpret_cast<const WORD*>(at(opt_off, 2));
    if (magic == nullptr) return info;
    DWORD import_rva = 0;
    if (*magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        auto opt = reinterpret_cast<const IMAGE_OPTIONAL_HEADER64*>(at(opt_off, sizeof(IMAGE_OPTIONAL_HEADER64)));
        if (opt != nullptr) import_rva = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    } else if (*magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        auto opt = reinterpret_cast<const IMAGE_OPTIONAL_HEADER32*>(at(opt_off, sizeof(IMAGE_OPTIONAL_HEADER32)));
        if (opt != nullptr) import_rva = opt->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    }
    const size_t sec_off = opt_off + fh->SizeOfOptionalHeader;
    auto to_offset = [&](DWORD rva) -> size_t {
        for (WORD i = 0; i < fh->NumberOfSections; ++i) {
            auto s = reinterpret_cast<const IMAGE_SECTION_HEADER*>(at(sec_off + i * sizeof(IMAGE_SECTION_HEADER), sizeof(IMAGE_SECTION_HEADER)));
            if (s == nullptr) break;
            const DWORD size = s->Misc.VirtualSize ? s->Misc.VirtualSize : s->SizeOfRawData;
            if (rva >= s->VirtualAddress && rva < s->VirtualAddress + size) {
                return static_cast<size_t>(rva - s->VirtualAddress) + s->PointerToRawData;
            }
        }
        return 0;
    };
    size_t desc_off = import_rva ? to_offset(import_rva) : 0;
    for (int n = 0; desc_off != 0 && n < 512; ++n, desc_off += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        auto d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(at(desc_off, sizeof(IMAGE_IMPORT_DESCRIPTOR)));
        if (d == nullptr || d->Name == 0) break;
        const size_t name_off = to_offset(d->Name);
        std::string name;
        for (size_t k = name_off; name_off != 0 && k < data.size() && data[k] != '\0' && name.size() < 260; ++k) {
            name += static_cast<char>(tolower(static_cast<unsigned char>(data[k])));
        }
        if (!name.empty()) info.imports.push_back(name);
    }
    return info;
}

// "python312.dll" -> "3.12" (also "python312_d.dll"); "" if the name is not a versioned Python DLL.
static std::string PythonVersionOf(const std::string& dll) {
    std::string n = dll;
    for (char& c : n) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    if (n.rfind("python3", 0) != 0) return "";
    std::string digits;
    for (size_t k = 7; k < n.size() && isdigit(static_cast<unsigned char>(n[k])); ++k) digits += n[k];
    return digits.empty() ? "" : "3." + digits;
}

static std::vector<std::string> PythonDllsIn(const fs::path& folder) {
    std::vector<std::string> found;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        const std::string name = entry.path().filename().string();
        if (!PythonVersionOf(name).empty() && entry.path().extension() == ".dll") found.push_back(name);
    }
    return found;
}

// The Python a venv was made from (pyvenv.cfg "home = ..."), or "" if python_home is not a venv.
static std::string VenvHome(const fs::path& python_home) {
    for (const fs::path& cfg : { python_home / "pyvenv.cfg", python_home.parent_path() / "pyvenv.cfg" }) {
        std::ifstream f(cfg);
        std::string line;
        while (std::getline(f, line)) {
            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = line.substr(0, eq);
            key.erase(key.find_last_not_of(" \t") + 1);
            if (key == "home") {
                std::string value = line.substr(eq + 1);
                value.erase(0, value.find_first_not_of(" \t"));
                value.erase(value.find_last_not_of(" \t\r") + 1);
                return value.empty() ? "(see " + cfg.string() + ")" : value;
            }
        }
    }
    return "";
}

static std::string DescribeLoadFailure(const fs::path& core, const fs::path& python_home, DWORD loadError) {
    const PeInfo pe = ReadPe(core);
    std::string needed;
    for (const auto& name : pe.imports) {
        if (!PythonVersionOf(name).empty()) needed = name;
    }
    const std::string where = "python_path (" + python_home.string() + ")";
    if (pe.ok && pe.machine != IMAGE_FILE_MACHINE_AMD64) {
        return core.filename().string() + " is not a 64-bit DLL; GoldSim needs the x64 build of GSPy.";
    }
    if (needed.empty()) {
        return loadError == ERROR_MOD_NOT_FOUND
            ? "a DLL it needs is missing. Check that " + where + " is a 64-bit Python of the version this GSPy build targets."
            : "check that " + where + " is a 64-bit Python of the version this GSPy build targets.";
    }
    const std::string version = PythonVersionOf(needed);
    const fs::path python_dll = python_home / needed;
    std::error_code ec;
    if (!fs::exists(python_dll, ec)) {
        const std::string venv_home = VenvHome(python_home);
        if (!venv_home.empty()) {
            return where + " is a virtual environment. Set python_path to the Python installation it was made from: " +
                   venv_home + " (packages installed only in the venv are then not available; install them there too).";
        }
        const std::vector<std::string> others = PythonDllsIn(python_home);
        if (!others.empty()) {
            std::string have;
            for (const auto& o : others) have += (have.empty() ? "" : ", ") + o;
            return "this GSPy build needs Python " + version + " (" + needed + "), but " + where + " holds Python " +
                   PythonVersionOf(others.front()) + " (" + have + "). Point python_path at a 64-bit Python " + version +
                   ", or use the GSPy build made for Python " + PythonVersionOf(others.front()) + ".";
        }
        return where + " has no " + needed + ". It must be the folder that holds python.exe and " + needed +
               " of a 64-bit Python " + version + ".";
    }
    const PeInfo py = ReadPe(python_dll);
    if (py.ok && py.machine != IMAGE_FILE_MACHINE_AMD64) {
        return where + " holds a 32-bit Python; GoldSim needs a 64-bit Python " + version + ".";
    }
    return needed + " is in " + where + ", but a DLL it or the bridge needs is missing (often vcruntime140.dll: "
           "install the Microsoft Visual C++ Redistributable (x64), or use the portable GSPy release, which includes it).";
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
        error = "could not load " + core.filename().string() + " (Windows error " + std::to_string(loadError) + "): " +
                DescribeLoadFailure(core, python_home, loadError);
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
