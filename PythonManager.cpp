#include <cstdlib>

// Includes and macro definitions for Python and NumPy
#ifdef _DEBUG
    #undef _DEBUG
    #include <Python.h>
    #define _DEBUG
#else
    #include <Python.h>
#endif
#define NPY_NO_DEPRECATED_API NPY_1_22_API_VERSION
#include <numpy/ndarrayobject.h>

#include "PythonManager.h"
#include "GSPY_Error.h"
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include <chrono>
#include <iomanip>
#include <sstream>
#include "json.hpp"
#include "Logger.h"
#include "TimeSeriesManager.h"
#include "ConfigManager.h"
#include "LookupTableManager.h"
#include "GSPy_PyUtil.h"
#include <algorithm>

using json = nlohmann::json;

static json config;
static PyObject* pModule = nullptr;
static PyObject* pFunc = nullptr;

// =================================================================
// Python-Callable Logging Function
// =================================================================

// Global pointer to store error message for GoldSim (static - internal use only)
static std::string* g_python_error_message = nullptr;

// Python-callable logging function (static - internal use only)
static PyObject* PythonLog(PyObject* self, PyObject* args) {
    const char* message;
    int level = 2; // Default to INFO level
    
    // Parse arguments: message (required), level (optional)
    if (!PyArg_ParseTuple(args, "s|i", &message, &level)) {
        return nullptr;
    }
    
    // Call the appropriate logging function based on level
    switch (level) {
        case 0:
            LogError(std::string(message));
            break;
        case 1:
            LogWarning(std::string(message));
            break;
        case 2:
            LogInfo(std::string(message));
            break;
        case 3:
            LogDebug(std::string(message));
            break;
        default:
            LogInfo(std::string(message)); // Default to INFO
            break;
    }
    
    Py_RETURN_NONE;
}

// Python-callable error function that signals a fatal error to GoldSim
// NOTE: For 64-bit DLLs running in separate process space, we cannot pass
// pointers to GoldSim. Instead, we raise a Python exception that C++ will catch.
static PyObject* PythonError(PyObject* self, PyObject* args) {
    const char* message;
    
    // Parse arguments: message (required)
    if (!PyArg_ParseTuple(args, "s", &message)) {
        return nullptr;
    }
    
    // Log the error
    LogError(std::string(message));
    
    // Store the error message for GoldSim
    if (g_python_error_message == nullptr) {
        g_python_error_message = new std::string(message);
    } else {
        *g_python_error_message = message;
    }
    
    LogDebug("gspy.error() called, message stored: " + std::string(message));
    
    // Raise a Python RuntimeError with the message
    // This will cause PyObject_CallObject to return NULL, triggering our error handling
    PyErr_SetString(PyExc_RuntimeError, message);
    
    return nullptr;  // Return NULL to indicate an exception occurred
}

// Method definition for the gspy module
static PyMethodDef GSPyMethods[] = {
    {"log", PythonLog, METH_VARARGS, "Write a message to the GSPy log file"},
    {"error", PythonError, METH_VARARGS, "Signal a fatal error to GoldSim and terminate the simulation"},
    {nullptr, nullptr, 0, nullptr} // Sentinel
};

// Module definition
static struct PyModuleDef gspymodule = {
    PyModuleDef_HEAD_INIT,
    "gspy",     // module name
    nullptr,    // module documentation
    -1,         // size of per-interpreter state, -1 if global
    GSPyMethods
};

// Module initialization function
PyObject* PyInit_gspy(void) {
    return PyModule_Create(&gspymodule);
}

// =================================================================
// ## Specialized Cohorts (Private Helper Functions) ##
// =================================================================
// Error from the last failed initialization, repeated if GoldSim calls again (e.g. calculate after a failed init).
static std::string g_init_error;
static bool g_numpy_ready = false;

static std::string config_name() {
    return std::filesystem::path(GetConfigFilename()).filename().string();
}

// Describes item i of "inputs"/"outputs" for messages, e.g. output 2 ("Flow").
static std::string describe_item(const char* section, size_t i, const json& item) {
    std::string what = std::string(section) == "inputs" ? "input " : "output ";
    what += std::to_string(i + 1);
    if (item.is_object() && item.contains("name") && item["name"].is_string()) {
        what += " (\"" + item["name"].get<std::string>() + "\")";
    }
    return what;
}

// Checks the configuration and fills in defaults, so later code can index it safely.
// Returns an empty string when valid, otherwise a message naming the file and the problem.
static std::string validate_config() {
    const std::string file = config_name();
    if (!config.is_object()) return file + ": the file must contain a JSON object { ... }.";

    for (const char* key : { "python_path", "script_path" }) {
        if (!config.contains(key)) return file + ": \"" + key + "\" is missing.";
        if (!config[key].is_string() || config[key].get<std::string>().empty())
            return file + ": \"" + key + "\" must be a non-empty text value.";
    }
    if (!config.contains("function_name")) {
        config["function_name"] = "process_data";
    }
    else if (!config["function_name"].is_string() || config["function_name"].get<std::string>().empty()) {
        return file + ": \"function_name\" must be a non-empty text value.";
    }

    const std::string script = config["script_path"].get<std::string>();
    if (script.find_first_of("/\\") != std::string::npos) {
        return file + ": \"script_path\" must be a file name only (e.g. \"my_model.py\"), with the script in the same folder as the DLL. Got \"" + script + "\".";
    }
    {
        std::error_code ec;
        std::filesystem::path in_dll_dir = std::filesystem::path(GetBaseDirectory()) / std::filesystem::u8path(script);
        if (!std::filesystem::exists(in_dll_dir, ec) && !std::filesystem::exists(std::filesystem::u8path(script), ec)) {
            return file + ": the script \"" + script + "\" was not found. Expected " + in_dll_dir.string() + ".";
        }
    }

    for (const char* section : { "inputs", "outputs" }) {
        if (!config.contains(section)) return file + ": \"" + section + "\" is missing (use [] if there are none).";
        if (!config[section].is_array()) return file + ": \"" + section + "\" must be a list [ ... ].";
        const bool is_output = std::string(section) == "outputs";
        json& items = config[section];
        for (size_t i = 0; i < items.size(); ++i) {
            json& item = items[i];
            const std::string what = file + ": " + describe_item(section, i, item);
            if (!item.is_object()) return what + " must be an object { \"name\": ..., \"type\": ... }.";
            if (!item.contains("type") || !item["type"].is_string()) return what + " has no \"type\".";

            std::string type = item["type"].get<std::string>();
            std::transform(type.begin(), type.end(), type.begin(), ::tolower);
            const bool known = type == "scalar" || type == "vector" || type == "matrix" || type == "timeseries" ||
                               (is_output && type == "table");
            if (!known) {
                if (!is_output && type == "table") return what + ": \"table\" can only be used for outputs.";
                return what + ": unknown type \"" + item["type"].get<std::string>() + "\". Use " +
                       (is_output ? "scalar, vector, matrix, timeseries or table." : "scalar, vector, matrix or timeseries.");
            }
            item["type"] = type;

            if (!item.contains("dimensions")) item["dimensions"] = json::array();
            const json& dims = item["dimensions"];
            if (!dims.is_array()) return what + ": \"dimensions\" must be a list, e.g. [] or [3] or [2, 4].";
            for (const auto& d : dims) {
                if (!d.is_number_integer() || d.get<long long>() < 1)
                    return what + ": \"dimensions\" must contain whole numbers of 1 or more, got " + dims.dump() + ".";
            }
            const size_t n = dims.size();
            if (type == "scalar" && n != 0) return what + ": a scalar has \"dimensions\": [], got " + dims.dump() + ".";
            if (type == "vector" && n != 1) return what + ": a vector needs one dimension, e.g. [3], got " + dims.dump() + ".";
            if (type == "matrix" && n != 2) return what + ": a matrix needs two dimensions, e.g. [2, 4], got " + dims.dump() + ".";
            if (type == "timeseries" && n > 2) return what + ": a time series has [], [rows] or [rows, cols] as dimensions, got " + dims.dump() + ".";

            if (is_output && type == "timeseries") {
                if (!item.contains("max_points"))
                    return what + ": a time series output needs \"max_points\" (the most time points the script will return).";
                if (!item["max_points"].is_number_integer() || item["max_points"].get<long long>() < 1)
                    return what + ": \"max_points\" must be a whole number of 1 or more.";
            }
            if (is_output && type == "table") {
                if (!item.contains("max_elements"))
                    return what + ": a table output needs \"max_elements\" (room to reserve for the table).";
                if (!item["max_elements"].is_number_integer() || item["max_elements"].get<long long>() < 1)
                    return what + ": \"max_elements\" must be a whole number of 1 or more.";
            }
        }
    }
    return "";
}

static std::string read_config() {
    std::string config_path = GetConfigFilename();
    std::ifstream f(config_path);
    if (f.is_open()) {
        std::string file_contents((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        try {
            config = json::parse(file_contents);
        }
        catch (json::parse_error& e) {
            config = json();
            LogError("JSON parse error in " + config_path + ": " + std::string(e.what()));
            return config_name() + " is not valid JSON: " + std::string(e.what());
        }
        std::string problem = validate_config();
        if (!problem.empty()) {
            config = json();  // read it again (after the user fixes it) on the next call
            return problem;
        }
        LogInfo("Loaded configuration: " + config_path);
        return "";
    }
    else {
        LogError("Error: Could not open configuration file at: " + config_path);
        return "Could not open the configuration file " + config_path;
    }
}

// Helper function to calculate total elements from dimensions array
static int calculate_total_elements(const json& dimensions) {
    if (dimensions.empty()) return 1; // Scalar
    int total = 1;
    for (int dim : dimensions) {
        total *= dim;
    }
    return total;
}

// --- Initializes the NumPy C-API (once per process) ---
static bool initialize_numpy(const std::string& python_home, std::string& errorMessage) {
    if (g_numpy_ready) return true;
    LogDebug("Initializing NumPy C-API...");

    // Import numpy explicitly first (required for Python 3.12+), so a failure has a readable reason.
    PyObject* pNumpy = PyImport_ImportModule("numpy");
    if (pNumpy == nullptr) {
        std::string traceback;
        std::string reason = gspy::FetchPythonError(&traceback);
        LogError("Importing NumPy failed:\n" + traceback);
        errorMessage = "NumPy could not be imported from the Python in python_path (" + python_home + "): " + reason +
                       ". Install it with: \"" + python_home + "\\python.exe\" -m pip install numpy";
        return false;
    }
    Py_DECREF(pNumpy);

    if (_import_array() < 0) {
        std::string traceback;
        std::string reason = gspy::FetchPythonError(&traceback);
        LogError("NumPy C-API initialization failed:\n" + traceback);
        errorMessage = "NumPy in " + python_home + " could not be initialized (" + reason +
                       "). It may be too old or built for another Python version; GSPy needs NumPy 2.x.";
        return false;
    }

    g_numpy_ready = true;
    LogDebug("NumPy C-API initialized successfully.");
    return true;
}

// --- Adds the current directory to Python's search path ---
static bool add_script_path_to_sys() {
    static bool added = false;  // add once, not again on every retry after a failed start
    if (added) return true;
    added = true;
    PyObject* sys = PyImport_ImportModule("sys");
    if (!sys) return false;
    PyObject* path = PyObject_GetAttrString(sys, "path");
    if (!path) { Py_DECREF(sys); return false; }
    // The current directory (as before) and the DLL's own folder: GoldSim usually runs in the
    // model folder, but the script must not depend on the process's current directory.
    PyObject* dot = PyUnicode_FromString(".");
    if (dot) { PyList_Append(path, dot); Py_DECREF(dot); }
    std::string base_dir = GetBaseDirectory();
    PyObject* dll_dir = PyUnicode_DecodeMBCS(base_dir.c_str(), static_cast<Py_ssize_t>(base_dir.size()), "replace");
    if (dll_dir) { PyList_Append(path, dll_dir); Py_DECREF(dll_dir); }
    Py_DECREF(path);
    Py_DECREF(sys);
    return true;
}

// --- Loads the user's script and gets the target function ---
static bool load_script_and_function(std::string& errorMessage) {
    std::string script_path_full = config["script_path"];
    std::string function_name = config["function_name"];

    std::string script_path_module = script_path_full;
    if (script_path_module.size() > 3 && script_path_module.compare(script_path_module.size() - 3, 3, ".py") == 0) {
        script_path_module = script_path_module.substr(0, script_path_module.size() - 3);
    }

    Py_XDECREF(pFunc);
    pFunc = nullptr;
    Py_XDECREF(pModule);
    pModule = PyImport_ImportModule(script_path_module.c_str());
    if (pModule == nullptr) {
        std::string traceback;
        std::string reason = gspy::FetchPythonError(&traceback);
        LogError("Loading script '" + script_path_full + "' failed:\n" + traceback);
        errorMessage = "Could not load the Python script '" + script_path_full + "': " + reason;
        if (reason.rfind("ModuleNotFoundError", 0) == 0) {
            errorMessage += ". Install the missing package into the Python in python_path (python.exe -m pip install <package>).";
        }
        return false;
    }

    PyObject* func = PyObject_GetAttrString(pModule, function_name.c_str());
    if (func == nullptr) {
        PyErr_Clear();
        errorMessage = "The script '" + script_path_full + "' has no function named '" + function_name +
                       "'. Check \"function_name\" in " + config_name() + ".";
        LogError(errorMessage);
        return false;
    }
    if (!PyCallable_Check(func)) {
        errorMessage = "'" + function_name + "' in '" + script_path_full + "' is a " + gspy::TypeName(func) +
                       ", not a function. Check \"function_name\" in " + config_name() + ".";
        Py_DECREF(func);
        LogError(errorMessage);
        return false;
    }
    pFunc = func;
    LogDebug("Loaded function '" + function_name + "' from script '" + script_path_full + "'.");
    return true;
}

// This function prepares the tuple of arguments to be sent to Python.
static PyObject* MarshalInputsToPython(const json& inputs_config, double* inargs) {
    LogDebug("Preparing " + std::to_string(inputs_config.size()) + " input argument(s) for Python.");
    PyObject* pArgs = PyTuple_New(inputs_config.size());
    double* current_inarg_pointer = inargs; // Use a pointer we can advance

    for (int i = 0; i < inputs_config.size(); ++i) {
        const auto& input = inputs_config[i];
        std::string type = input["type"];
        PyObject* pValue = nullptr;

        LogDebug("  Input #" + std::to_string(i) + ": Type='" + type + "'");

        if (type == "timeseries") {
            // Delegate to our specialist
            pValue = MarshalGoldSimTimeSeriesToPython(current_inarg_pointer, input);
        }
        else if (type == "scalar") {
            pValue = PyFloat_FromDouble(*current_inarg_pointer);
            current_inarg_pointer += 1; // Advance pointer by 1
        }
        else { // Vector or Matrix
            int num_elements = calculate_total_elements(input["dimensions"]);
            const auto& dims_json = input["dimensions"];
            std::vector<npy_intp> dims_vec;
            for (const auto& dim : dims_json) {
                dims_vec.push_back(dim.get<npy_intp>());
            }
            pValue = PyArray_SimpleNewFromData(static_cast<int>(dims_vec.size()), dims_vec.data(), NPY_FLOAT64, current_inarg_pointer);
            current_inarg_pointer += num_elements; // Advance pointer by the size of the array
        }
        if (pValue == nullptr || pValue == Py_None) {
            Py_XDECREF(pValue);
            Py_DECREF(pArgs);
            return nullptr;
        }
        PyTuple_SetItem(pArgs, i, pValue); // Steals reference to pValue
    }
    return pArgs;
}

// This function checks the values Python returned against the "outputs" in the configuration and
// copies them to GoldSim. Every mismatch is an error with a message: a wrong count, None, text, or an
// array of the wrong size must never reach GoldSim as a silent -1 or as stray memory.
static bool MarshalOutputsToCpp(PyObject* pResultTuple, const json& outputs_config, double* outargs, std::string& errorMessage) {
    const std::string func = config["function_name"].get<std::string>();
    const size_t expected = outputs_config.size();
    const std::string listed = config_name() + " lists " + std::to_string(expected) + " output" + (expected == 1 ? "" : "s");

    if (!PyTuple_Check(pResultTuple)) {
        errorMessage = func + "() must return a tuple of " + std::to_string(expected) + " value" + (expected == 1 ? "" : "s") +
                       " (" + listed + "), but returned a " + gspy::TypeName(pResultTuple) + "." +
                       (expected == 1 ? " For one output write: return (value,)" : "");
        LogError(errorMessage);
        Py_DECREF(pResultTuple);
        return false;
    }
    const Py_ssize_t returned = PyTuple_Size(pResultTuple);
    if (returned != static_cast<Py_ssize_t>(expected)) {
        errorMessage = func + "() returned " + std::to_string(returned) + " value" + (returned == 1 ? "" : "s") +
                       ", but " + listed + ". They must match, in the same order.";
        LogError(errorMessage);
        Py_DECREF(pResultTuple);
        return false;
    }

    LogDebug("Python call successful. Processing " + std::to_string(returned) + " result(s).");
    double* current_outarg_pointer = outargs;

    for (Py_ssize_t i = 0; i < returned; ++i) {
        PyObject* pItem = PyTuple_GetItem(pResultTuple, i);
        const auto& output_config = outputs_config[i];
        const std::string type = output_config["type"];
        const std::string what = func + "() " + describe_item("outputs", static_cast<size_t>(i), output_config);
        LogDebug("  Output #" + std::to_string(i) + ": Type='" + type + "'");

        bool ok = true;
        std::string problem;
        if (type == "timeseries") {
            ok = MarshalPythonTimeSeriesToGoldSim(pItem, output_config, current_outarg_pointer, problem);
        }
        else if (type == "table") {
            ok = MarshalPythonLookupTableToGoldSim(pItem, output_config, current_outarg_pointer, problem);
        }
        else {
            // scalar, vector or matrix
            std::vector<Py_ssize_t> dims;
            for (const auto& d : output_config["dimensions"]) dims.push_back(d.get<Py_ssize_t>());
            const Py_ssize_t expected_size = calculate_total_elements(output_config["dimensions"]);
            gspy::Float64Array arr;
            std::string conv;
            if (!gspy::ToFloat64Array(pItem, arr, conv)) {
                ok = false;
                problem = "a " + type + (type == "scalar" ? " (a number)" : " (an array of numbers)") + " is needed, but it " + conv + ".";
            }
            else if (arr.size != expected_size || !gspy::SameShapeIgnoringOnes(arr.shape, dims)) {
                ok = false;
                problem = type == "scalar"
                    ? "a single number is needed, but it got an array of shape " + gspy::ShapeText(arr.shape) + "."
                    : "shape " + gspy::ShapeText(dims) + " (" + std::to_string(expected_size) + " values) is needed, as in \"dimensions\", but it got shape " +
                      gspy::ShapeText(arr.shape) + " (" + std::to_string(arr.size) + (arr.size == 1 ? " value)." : " values).");
            }
            else {
                memcpy(current_outarg_pointer, arr.data(), static_cast<size_t>(expected_size) * sizeof(double));
                current_outarg_pointer += expected_size;
            }
        }

        if (!ok) {
            if (problem.empty()) problem = gspy::FetchPythonError();
            if (problem.empty()) problem = "the value could not be converted.";
            errorMessage = what + ": " + problem;
            LogError(errorMessage);
            PyErr_Clear();
            Py_DECREF(pResultTuple);
            return false;
        }
    }
    Py_DECREF(pResultTuple);
    return true;
}

// =================================================================
// ## The Commander (Public Functions) ##
// =================================================================

// --- The main InitializePython function ---
static bool InitializePythonImpl(std::string& errorMessage) {
    if (Py_IsInitialized() && pFunc != nullptr) {
        return true;
    }

    Log("--- Initializing Python Manager ---");

    if (config.empty()) {
        errorMessage = read_config();
        if (!errorMessage.empty()) {
            LogError("Error reading config: " + errorMessage);
            return false;
        }
    }

    std::string python_home;
    {
        std::filesystem::path p = std::filesystem::u8path(config["python_path"].get<std::string>());
        if (p.is_relative()) {
            p = std::filesystem::absolute(std::filesystem::path(GetBaseDirectory()) / p);
        }
        python_home = p.lexically_normal().string();
        if (python_home.size() > 3 && (python_home.back() == '\\' || python_home.back() == '/')) python_home.pop_back();
        LogDebug("Using python_path: " + python_home);
    }

    if (!Py_IsInitialized()) {
        LogInfo("Python interpreter is initializing...");

        // Validate the Python folder before calling the Python C-API. (Messages go to GoldSim; no
        // message boxes, which would block GoldSim's DLL server and any unattended run.)
        std::error_code ec;
        bool dir_exists = std::filesystem::exists(python_home, ec) && std::filesystem::is_directory(python_home, ec);
        if (!dir_exists) {
            errorMessage = "python_path folder not found: " + python_home + " (set in " + config_name() + ").";
            LogError(errorMessage);
            return false;
        }

        std::string expected_dll = "python" + std::to_string(PY_MAJOR_VERSION) + std::to_string(PY_MINOR_VERSION) + ".dll";
        if (!std::filesystem::exists(std::filesystem::path(python_home) / expected_dll, ec)) {
            std::string expected_ver_str = std::to_string(PY_MAJOR_VERSION) + "." + std::to_string(PY_MINOR_VERSION);
            // Name what is there instead: another version's DLL, or a virtual environment.
            std::string found;
            for (const auto& entry : std::filesystem::directory_iterator(python_home, ec)) {
                const std::string name = entry.path().filename().string();
                if (name.size() > 11 && _strnicmp(name.c_str(), "python3", 7) == 0 && entry.path().extension() == ".dll" &&
                    isdigit(static_cast<unsigned char>(name[7]))) {
                    found += (found.empty() ? "" : ", ") + name;
                }
            }
            errorMessage = "Python version mismatch: this GSPy build needs 64-bit Python " + expected_ver_str + " (" + expected_dll +
                           "), but python_path (" + python_home + ") ";
            if (!found.empty()) {
                errorMessage += "holds " + found + ". Point python_path at a Python " + expected_ver_str +
                                " installation, or use a GSPy build made for that Python.";
            } else if (std::filesystem::exists(std::filesystem::path(python_home) / "pyvenv.cfg", ec)) {
                errorMessage += "is a virtual environment. Set python_path to the Python installation it was made from "
                                "(the 'home' line in its pyvenv.cfg).";
            } else {
                errorMessage += "has no " + expected_dll + ". It must be the folder holding python.exe and " + expected_dll + ".";
            }
            errorMessage += " (python_path is set in " + config_name() + ".)";
            LogError(errorMessage);
            return false;
        }

        PyConfig py_config;
        PyConfig_InitPythonConfig(&py_config);

        PyStatus status = PyConfig_SetBytesString(&py_config, &py_config.home, python_home.c_str());
        if (PyStatus_Exception(status)) {
            errorMessage = "Could not use python_path " + python_home + (status.err_msg ? std::string(": ") + status.err_msg : std::string());
            LogError(errorMessage);
            PyConfig_Clear(&py_config);
            return false;
        }

        // Register the gspy module before initializing Python
        if (PyImport_AppendInittab("gspy", PyInit_gspy) == -1) {
            errorMessage = "Internal error: could not register the gspy module with Python.";
            LogError(errorMessage);
            PyConfig_Clear(&py_config);
            return false;
        }

        status = Py_InitializeFromConfig(&py_config);
        PyConfig_Clear(&py_config);
        if (PyStatus_Exception(status)) {
            errorMessage = "Python in " + python_home + " failed to start" +
                           (status.err_msg ? std::string(": ") + status.err_msg : std::string()) +
                           ". Check that it is a complete 64-bit Python installation.";
            LogError(errorMessage);
            return false;
        }
    }

    if (!initialize_numpy(python_home, errorMessage)) return false;
    if (!add_script_path_to_sys()) return false;
    if (!load_script_and_function(errorMessage)) return false;

    Log("--- Python Manager initialization successful ---");
    return true;
}

bool InitializePython(std::string& errorMessage) {
    bool ok = false;
    try {
        ok = InitializePythonImpl(errorMessage);
    }
    catch (const std::exception& e) {
        errorMessage = "Unexpected error while starting Python: " + std::string(e.what());
        LogError(errorMessage);
    }
    g_init_error = ok ? std::string() : errorMessage;
    return ok;
}

void FinalizePython() {
    // Keep Python interpreter, module, and in-memory cache warm across realizations.
    // GoldSim calls MethodID: 99 at the end of every realization.
    // By keeping Python initialized, realizations 2..N run in < 1 ms!
    LogDebug("Realization cleanup complete. Python interpreter kept active in memory.");
}

int GetNumberOfInputs() {
    if (config.empty()) return 0;

    int total_inputs = 0;
    for (const auto& input : config["inputs"]) {
        // If any input is a dynamic type, we must return -1.
        if (input["type"] == "timeseries") {
            LogDebug("GetNumberOfInputs detected a dynamic time series. Returning -1.");
            return -1;
        }
        total_inputs += calculate_total_elements(input["dimensions"]);
    }

    LogDebug("GetNumberOfInputs calculated a total of: " + std::to_string(total_inputs));
    return total_inputs;
}

int GetNumberOfOutputs() {
    if (config.empty()) return 0;

    int total_outputs = 0;
    for (const auto& output : config["outputs"]) {
        std::string type = output["type"];

        if (type == "timeseries") {
            // Your correct, detailed calculation for Time Series
            int max_points = output.value("max_points", 1);
            const auto& dims = output["dimensions"];
            int data_multiplier = 1;
            // Note: A scalar TS has 0 dims, a vector has 1, a matrix has 2.
            // The data array shape is (rows, cols, time_points).
            // data_multiplier here will be rows * cols.
            if (!dims.empty()) data_multiplier *= dims[0].get<int>(); // rows
            if (dims.size() > 1) data_multiplier *= dims[1].get<int>(); // cols

            // Total size = 8 metadata doubles + N timestamps + (N * rows * cols) data values
            total_outputs += 8 + max_points + (max_points * data_multiplier);
        }
        else if (type == "table") {
            // For tables, the structure is more complex, so we rely on the user's max_elements estimate.
            total_outputs += output.value("max_elements", 1);
        }
        else {
            // Standard calculation for fixed-size arrays (scalar, vector, matrix)
            total_outputs += calculate_total_elements(output["dimensions"]);
        }
    }

    LogDebug("GetNumberOfOutputs calculated a total of: " + std::to_string(total_outputs));
    return total_outputs;
}

// --- The ExecuteCalculation function is now a clean, high-level commander ---
void ExecuteCalculation(double* inargs, double* outargs, std::string& errorMessage) {
    LogInfo("--- Executing Calculation Cycle ---");
    if (!pFunc) {
        errorMessage = g_init_error.empty() ? "The Python function is not loaded (GSPy did not start)." : g_init_error;
        LogError(errorMessage);
        return;
    }

    // 1. Delegate argument preparation
    PyObject* pArgs = MarshalInputsToPython(config["inputs"], inargs);
    if (!pArgs) {
        std::string reason = gspy::FetchPythonError();
        errorMessage = "Could not pass the GoldSim inputs to Python" + (reason.empty() ? std::string(".") : ": " + reason);
        LogError(errorMessage);
        return;
    }

    // 2. Call the Python function
    LogDebug("Calling Python function...");
    PyObject* pResultTuple = PyObject_CallObject(pFunc, pArgs);
    Py_DECREF(pArgs);

    // 2.5. Check if Python raised an exception (including from gspy.error())
    if (pResultTuple == nullptr) {
        // Python exception occurred
        if (g_python_error_message != nullptr && !g_python_error_message->empty()) {
            // gspy.error() was called - use the stored message
            errorMessage = "GSPy Error: " + *g_python_error_message;
            LogDebug("Python signaled fatal error via gspy.error(): " + *g_python_error_message);
            g_python_error_message->clear();
            PyErr_Clear();
        } else {
            // Any other exception: full traceback to the log, one line to GoldSim.
            std::string traceback;
            std::string reason = gspy::FetchPythonError(&traceback);
            LogError("Python exception in " + config["function_name"].get<std::string>() + "():\n" + traceback);
            errorMessage = "Python error in " + config["function_name"].get<std::string>() + "(): " + reason +
                           ". Full traceback in " + std::filesystem::path(GetLogFilename()).filename().string() + ".";
        }
        return;
    }

    // 2.6. Check if gspy.error() was called but Python still returned successfully
    // (This shouldn't happen with the new implementation, but keep as safety check)
    if (g_python_error_message != nullptr && !g_python_error_message->empty()) {
        errorMessage = "GSPy Error: " + *g_python_error_message;
        LogDebug("Python signaled fatal error: " + errorMessage);
        g_python_error_message->clear();
        Py_DECREF(pResultTuple);
        return;
    }

    // 3. Delegate result processing
    if (!MarshalOutputsToCpp(pResultTuple, config["outputs"], outargs, errorMessage)) {
        // MarshalOutputsToCpp handles its own error logging and Py_DECREF
        return;
    }

    LogInfo("--- Calculation Cycle Complete ---");
}