#ifdef _DEBUG
    #undef _DEBUG
    #include <Python.h>
    #define _DEBUG
#else
    #include <Python.h>
#endif
#define NPY_NO_DEPRECATED_API NPY_1_7_API_VERSION
#include "numpy/ndarrayobject.h"

#include "TimeSeriesManager.h"
#include "Logger.h"
#include "GSPy_PyUtil.h"
#include <vector>
#include <sstream>
#include <string>
#include <algorithm>
#include <iomanip>

PyObject* MarshalGoldSimTimeSeriesToPython(double*& current_inarg_pointer, const nlohmann::json& config) {
    static bool numpy_initialized = false;
    if (!numpy_initialized) {
        if (_import_array() < 0) {
            LogError("Error: Could not initialize NumPy C-API in TimeSeriesManager.");
            PyErr_Print();
            Py_INCREF(Py_None);
            return Py_None;
        }
        numpy_initialized = true;
    }
    Log("--- TimeSeriesManager: Marshalling GoldSim Time Series to Python ---");

    double ts_id = *current_inarg_pointer++;
    double format_version = *current_inarg_pointer++;
    double time_basis = *current_inarg_pointer++;
    double data_type = *current_inarg_pointer++;
    long num_rows = static_cast<long>(*current_inarg_pointer++);
    long num_cols = static_cast<long>(*current_inarg_pointer++);
    long num_series = static_cast<long>(*current_inarg_pointer++);
    long num_time_points = static_cast<long>(*current_inarg_pointer++);

    LogDebug("  TS Header: ts_id=" + std::to_string(static_cast<int>(ts_id)) +
             ", format_version=" + std::to_string(static_cast<int>(format_version)) +
             ", time_basis=" + std::to_string(static_cast<int>(time_basis)) +
             ", data_type=" + std::to_string(static_cast<int>(data_type)) +
             ", num_rows=" + std::to_string(num_rows) +
             ", num_cols=" + std::to_string(num_cols) +
             ", num_series=" + std::to_string(num_series) +
             ", num_time_points=" + std::to_string(num_time_points));

    npy_intp time_dims[] = { num_time_points };
    PyObject* py_timestamps = PyArray_SimpleNewFromData(1, time_dims, NPY_FLOAT64, current_inarg_pointer);
    current_inarg_pointer += num_time_points;

    long data_size = num_time_points;
    std::vector<npy_intp> data_dims_vec;
    data_dims_vec.push_back(num_time_points);

    if (num_cols > 0) {
        data_dims_vec.insert(data_dims_vec.begin(), num_cols);
        data_size *= num_cols;
    }
    if (num_rows > 0) {
        data_dims_vec.insert(data_dims_vec.begin(), num_rows);
        data_size *= num_rows;
    }

    PyObject* py_data = PyArray_SimpleNewFromData(static_cast<int>(data_dims_vec.size()), data_dims_vec.data(), NPY_FLOAT64, current_inarg_pointer);
    current_inarg_pointer += data_size;

    PyObject* py_dict = PyDict_New();
    PyDict_SetItemString(py_dict, "time_basis", PyFloat_FromDouble(time_basis));
    PyDict_SetItemString(py_dict, "data_type", PyFloat_FromDouble(data_type));
    PyDict_SetItemString(py_dict, "timestamps", py_timestamps);
    PyDict_SetItemString(py_dict, "data", py_data);

    LogDebug("  TS Marshalling: Successfully created Python dictionary.");
    return py_dict;
}

bool MarshalPythonTimeSeriesToGoldSim(PyObject* py_object, const nlohmann::json& config, double*& current_outarg_pointer, std::string& errorMessage) {
    // On failure errorMessage describes the problem; the caller adds which output it was.
    try {
        Log("--- GSPy TimeSeriesManager: Marshalling Python Time Series to GoldSim ---");

        if (py_object == nullptr || py_object == Py_None) {
            errorMessage = "a time series (a NumPy array, or a dict with \"timestamps\" and \"data\") is needed, but it got None.";
            return false;
        }

        PyObject* py_timestamps = nullptr;
        PyObject* py_data = nullptr;
        double time_basis = 1.0; // Default: Calendar Dates (Julian days 25569.0 = Jan 1, 1970)
        double data_type = 1.0;  // Constant over next time interval

        // Read optional overrides from JSON config if provided
        if (config.contains("time_basis")) {
            if (config["time_basis"].is_string()) {
                std::string tb = config["time_basis"].get<std::string>();
                std::transform(tb.begin(), tb.end(), tb.begin(), ::tolower);
                time_basis = (tb.find("elapsed") != std::string::npos) ? 0.0 : 1.0;
            } else if (config["time_basis"].is_number()) {
                time_basis = config["time_basis"].get<double>();
            }
        }
        if (config.contains("data_type")) {
            if (config["data_type"].is_string()) {
                std::string dt = config["data_type"].get<std::string>();
                std::transform(dt.begin(), dt.end(), dt.begin(), ::tolower);
                if (dt.find("instant") != std::string::npos) data_type = 0.0;
                else if (dt.find("change") != std::string::npos) data_type = 2.0;
                else if (dt.find("discrete") != std::string::npos) data_type = 3.0;
                else data_type = 1.0;
            } else if (config["data_type"].is_number()) {
                data_type = config["data_type"].get<double>();
            }
        }

        // Mode A: User returned a dictionary
        if (PyDict_Check(py_object)) {
            py_timestamps = PyDict_GetItemString(py_object, "timestamps");
            py_data = PyDict_GetItemString(py_object, "data");
            if (py_timestamps == Py_None) py_timestamps = nullptr;

            PyObject* tb_obj = PyDict_GetItemString(py_object, "time_basis");
            if (tb_obj && PyFloat_Check(tb_obj)) time_basis = PyFloat_AsDouble(tb_obj);
            else if (tb_obj && PyLong_Check(tb_obj)) time_basis = static_cast<double>(PyLong_AsLong(tb_obj));

            PyObject* dt_obj = PyDict_GetItemString(py_object, "data_type");
            if (dt_obj && PyFloat_Check(dt_obj)) data_type = PyFloat_AsDouble(dt_obj);
            else if (dt_obj && PyLong_Check(dt_obj)) data_type = static_cast<double>(PyLong_AsLong(dt_obj));

            if (!py_data) {
                errorMessage = "the time series dict has no \"data\" key.";
                return false;
            }
        } else {
            // Mode B: Pure Array Mode (User returned raw NumPy array)
            py_data = py_object;
        }

        // Data as float64, C order, with the shape "dimensions" implies:
        // (points,), (rows, points) or (rows, cols, points).
        gspy::Float64Array data;
        std::string conv;
        if (!gspy::ToFloat64Array(py_data, data, conv)) {
            errorMessage = "time series \"data\" must be numbers, but it " + conv;
            return false;
        }
        std::vector<Py_ssize_t> dims;
        for (const auto& d : config["dimensions"]) dims.push_back(d.get<Py_ssize_t>());
        const size_t want_ndim = dims.size() + 1;
        std::string want_shape = dims.empty() ? std::string("(points,)")
            : dims.size() == 1 ? "(" + std::to_string(dims[0]) + ", points)"
            : "(" + std::to_string(dims[0]) + ", " + std::to_string(dims[1]) + ", points)";
        bool shape_ok = data.shape.size() == want_ndim;
        for (size_t k = 0; shape_ok && k < dims.size(); ++k) shape_ok = data.shape[k] == dims[k];
        if (!shape_ok) {
            errorMessage = "time series \"data\" must have shape " + want_shape + " for \"dimensions\": " + config["dimensions"].dump() +
                           ", but it has shape " + gspy::ShapeText(data.shape) + ".";
            return false;
        }
        const long long num_time_points = static_cast<long long>(data.shape.back());
        const long long max_points = config.value("max_points", 1LL);
        if (num_time_points < 1) {
            errorMessage = "the time series has no time points.";
            return false;
        }
        if (num_time_points > max_points) {
            errorMessage = "the time series has " + std::to_string(num_time_points) + " time points, more than \"max_points\": " +
                           std::to_string(max_points) + ". Raise max_points in the configuration.";
            return false;
        }
        const double num_rows = dims.size() >= 1 ? static_cast<double>(dims[0]) : 0.0;
        const double num_cols = dims.size() >= 2 ? static_cast<double>(dims[1]) : 0.0;

        // Timestamps: given (one per time point) or generated.
        gspy::Float64Array ts;
        std::vector<double> auto_timestamps;
        const double* ts_src = nullptr;
        if (py_timestamps) {
            if (!gspy::ToFloat64Array(py_timestamps, ts, conv)) {
                errorMessage = "time series \"timestamps\" must be numbers, but it " + conv;
                return false;
            }
            if (ts.size != num_time_points) {
                errorMessage = "time series \"timestamps\" has " + std::to_string(ts.size) + " values but \"data\" has " +
                               std::to_string(num_time_points) + " time points.";
                return false;
            }
            ts_src = ts.data();
        } else {
            auto_timestamps.resize(static_cast<size_t>(num_time_points));
            double base_time = (time_basis == 1.0) ? (25569.0 * 86400.0) : 0.0;
            double step = (time_basis == 1.0) ? 86400.0 : 1.0;
            for (long long i = 0; i < num_time_points; ++i) {
                auto_timestamps[static_cast<size_t>(i)] = base_time + static_cast<double>(i) * step;
            }
            ts_src = auto_timestamps.data();
        }
        LogDebug("  Python->GoldSim: data shape " + gspy::ShapeText(data.shape) + ", " + std::to_string(num_time_points) + " points.");

        // Write Header
        *current_outarg_pointer++ = 20.0;         // ts_id
        *current_outarg_pointer++ = -3.0;         // format version
        *current_outarg_pointer++ = time_basis;   // time basis (0=elapsed, 1=calendar)
        *current_outarg_pointer++ = data_type;    // data type (0=instantaneous, 1=constant)
        *current_outarg_pointer++ = num_rows;     // num_rows
        *current_outarg_pointer++ = num_cols;     // num_cols
        *current_outarg_pointer++ = 1.0;          // num_series

        // Write Timestamps
        *current_outarg_pointer++ = static_cast<double>(num_time_points);
        memcpy(current_outarg_pointer, ts_src, static_cast<size_t>(num_time_points) * sizeof(double));
        current_outarg_pointer += num_time_points;
        const double first_ts = ts_src[0];
        const double last_ts = ts_src[num_time_points - 1];
        LogInfo("  Python->GoldSim: wrote " + std::to_string(num_time_points) + " timestamps (Start=" + std::to_string(first_ts) + ", End=" + std::to_string(last_ts) + ").");

        // Proactive warning: Check if user passed calendar timestamps in days instead of seconds
        if (time_basis == 1.0 && last_ts > 0.0 && last_ts < 1000000.0) {
            LogWarning("================================================================================");
            LogWarning(" [GSPy WARNING] Calendar Time Series timestamps appear to be in DAYS, not SECONDS!");
            LogWarning("   Received max timestamp: " + std::to_string(last_ts));
            LogWarning("   GoldSim requires Calendar Time Series timestamps in SECONDS (Julian Day * 86,400.0).");
            LogWarning("   Example for 1970-01-01: 25,569.0 days * 86,400.0 s/day = 2,209,161,600.0 seconds.");
            LogWarning("   Passing days instead of seconds will cause GoldSim to clamp to the last value!");
            LogWarning("================================================================================");
        }

        // Write Data
        memcpy(current_outarg_pointer, data.data(), static_cast<size_t>(data.size) * sizeof(double));
        current_outarg_pointer += data.size;

        LogInfo("  Python->GoldSim: wrote " + std::to_string(data.size) + " data values to GoldSim (data_type=" + std::to_string(data_type) + ", time_basis=" + std::to_string(time_basis) + ").");
        return true;
    }
    catch (const std::exception& ex) {
        errorMessage = std::string("unexpected error while reading the time series: ") + ex.what();
        return false;
    }
}
