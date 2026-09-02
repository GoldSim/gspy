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
    try {
        Log("--- GSPy TimeSeriesManager: Marshalling Python Time Series to GoldSim ---");

        if (py_object == nullptr) {
            errorMessage = "Error: Python returned null object for Time Series output.";
            LogError(errorMessage);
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
            
            PyObject* tb_obj = PyDict_GetItemString(py_object, "time_basis");
            if (tb_obj && PyFloat_Check(tb_obj)) time_basis = PyFloat_AsDouble(tb_obj);
            else if (tb_obj && PyLong_Check(tb_obj)) time_basis = static_cast<double>(PyLong_AsLong(tb_obj));

            PyObject* dt_obj = PyDict_GetItemString(py_object, "data_type");
            if (dt_obj && PyFloat_Check(dt_obj)) data_type = PyFloat_AsDouble(dt_obj);
            else if (dt_obj && PyLong_Check(dt_obj)) data_type = static_cast<double>(PyLong_AsLong(dt_obj));

            if (!py_data) {
                errorMessage = "Error: Python Time Series dictionary is missing 'data' key.";
                LogError(errorMessage);
                return false;
            }
        } else {
            // Mode B: Pure Array Mode (User returned raw NumPy array)
            py_data = py_object;
        }

        // Access Data using standard Python buffer protocol
        Py_buffer data_view;
        if (PyObject_GetBuffer(py_data, &data_view, PyBUF_ND | PyBUF_STRIDES) != 0) {
            PyErr_Clear();
            if (PyObject_GetBuffer(py_data, &data_view, PyBUF_SIMPLE) != 0) {
                errorMessage = "Error: Cannot access memory buffer for Time Series 'data'.";
                LogError(errorMessage);
                return false;
            }
        }

        int ndim = data_view.ndim;
        double num_rows = 0.0;
        double num_cols = 0.0;
        long long num_time_points = 0;

        if (ndim == 1) {
            num_rows = 0.0;
            num_cols = 0.0;
            num_time_points = data_view.shape ? data_view.shape[0] : (data_view.len / sizeof(double));
        } else if (ndim == 2) {
            num_rows = static_cast<double>(data_view.shape[0]);
            num_cols = 0.0;
            num_time_points = data_view.shape[1];
        } else if (ndim == 3) {
            num_rows = static_cast<double>(data_view.shape[0]);
            num_cols = static_cast<double>(data_view.shape[1]);
            num_time_points = data_view.shape[2];
        } else {
            num_time_points = data_view.len / sizeof(double);
        }

        LogDebug("  Python->GoldSim: Array ndim = " + std::to_string(ndim) + ", num_rows = " + std::to_string(num_rows) + ", num_cols = " + std::to_string(num_cols) + ", num_pts = " + std::to_string(num_time_points));

        // Generate calendar Julian date timestamps (25569.0 * 86400.0 = Jan 1, 1970 in seconds) or elapsed days if not provided
        std::vector<double> auto_timestamps;
        if (!py_timestamps) {
            auto_timestamps.resize(num_time_points);
            double base_time = (time_basis == 1.0) ? (25569.0 * 86400.0) : 0.0;
            double step = (time_basis == 1.0) ? 86400.0 : 1.0;
            for (long long i = 0; i < num_time_points; ++i) {
                auto_timestamps[i] = base_time + static_cast<double>(i) * step;
            }
        }

        // Write Header
        *current_outarg_pointer++ = 20.0;         // ts_id
        *current_outarg_pointer++ = -3.0;         // format version
        *current_outarg_pointer++ = time_basis;   // time basis (0=elapsed, 1=calendar)
        *current_outarg_pointer++ = data_type;    // data type (0=instantaneous, 1=constant)
        *current_outarg_pointer++ = num_rows;     // num_rows
        *current_outarg_pointer++ = num_cols;     // num_cols
        *current_outarg_pointer++ = 1.0;          // num_series

        // Write Timestamps
        double first_ts = 0.0, last_ts = 0.0;
        if (py_timestamps) {
            Py_buffer ts_view;
            if (PyObject_GetBuffer(py_timestamps, &ts_view, PyBUF_SIMPLE) != 0) {
                PyBuffer_Release(&data_view);
                errorMessage = "Error: Cannot access memory buffer for Time Series 'timestamps'.";
                LogError(errorMessage);
                return false;
            }
            long long ts_count = ts_view.len / sizeof(double);
            *current_outarg_pointer++ = static_cast<double>(ts_count);
            double* ts_src = static_cast<double*>(ts_view.buf);
            first_ts = ts_src[0];
            last_ts = ts_src[ts_count - 1];
            memcpy(current_outarg_pointer, ts_view.buf, ts_view.len);
            current_outarg_pointer += ts_count;
            PyBuffer_Release(&ts_view);
            LogInfo("  Python->GoldSim: Successfully wrote " + std::to_string(ts_count) + " timestamps (Start=" + std::to_string(first_ts) + ", End=" + std::to_string(last_ts) + ").");
        } else {
            long long ts_count = static_cast<long long>(auto_timestamps.size());
            *current_outarg_pointer++ = static_cast<double>(ts_count);
            first_ts = auto_timestamps[0];
            last_ts = auto_timestamps[ts_count - 1];
            memcpy(current_outarg_pointer, auto_timestamps.data(), ts_count * sizeof(double));
            current_outarg_pointer += ts_count;
            LogInfo("  Python->GoldSim: Successfully wrote " + std::to_string(ts_count) + " calendar timestamps (Start=" + std::to_string(first_ts) + ", End=" + std::to_string(last_ts) + ").");
        }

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
        long long total_data_doubles = data_view.len / sizeof(double);
        double* data_src = static_cast<double*>(data_view.buf);
        memcpy(current_outarg_pointer, data_view.buf, data_view.len);
        current_outarg_pointer += total_data_doubles;

        // Log visual sample of data written
        if (num_rows >= 4 && num_time_points >= 250) {
            long long row3_offset = 3 * num_time_points;
            std::stringstream ss;
            ss << "  Data Sample [Catchment 3 / GH_ER1]: Day 0=" << data_src[row3_offset]
               << ", Day 150=" << data_src[row3_offset + 150]
               << ", Day 243=" << data_src[row3_offset + 243]
               << ", Day 47481=" << data_src[row3_offset + num_time_points - 1];
            LogInfo(ss.str());
        }

        PyBuffer_Release(&data_view);

        LogInfo("  Python->GoldSim: Successfully wrote " + std::to_string(total_data_doubles) + " data values to GoldSim (data_type=" + std::to_string(data_type) + ", time_basis=" + std::to_string(time_basis) + ").");
        return true;
    }
    catch (const std::exception& ex) {
        errorMessage = std::string("C++ Exception in TimeSeries marshalling: ") + ex.what();
        LogError(errorMessage);
        return false;
    }
    catch (...) {
        errorMessage = "Unknown critical exception in TimeSeries marshalling.";
        LogError(errorMessage);
        return false;
    }
}