// Required includes for Python/NumPy
#ifdef _DEBUG
    #undef _DEBUG
    #include <Python.h>
    #define _DEBUG
#else
    #include <Python.h>
#endif

#define NPY_NO_DEPRECATED_API NPY_1_7_API_VERSION
#include "numpy/ndarrayobject.h"

#include "LookupTableManager.h"
#include "Logger.h"
#include "GSPy_PyUtil.h"
#include <vector>


// Reads dict[key] as a float64 array. On failure sets errorMessage (phrased to follow "output N: ").
static bool get_table_array(PyObject* py_dict, const char* key, gspy::Float64Array& out, std::string& errorMessage) {
    PyObject* py_item = PyDict_GetItemString(py_dict, key);
    if (!py_item) {
        errorMessage = "the table dict has no \"" + std::string(key) + "\" key.";
        return false;
    }
    std::string conv;
    if (!gspy::ToFloat64Array(py_item, out, conv)) {
        errorMessage = "table \"" + std::string(key) + "\" must be numbers, but it " + conv;
        return false;
    }
    return true;
}

bool MarshalPythonLookupTableToGoldSim(PyObject* py_object, const nlohmann::json& config, double*& current_outarg_pointer, std::string& errorMessage) {
    // On failure errorMessage describes the problem; the caller adds which output it was.
    Log("--- LookupTableManager: Marshalling Python Lookup Table to GoldSim ---");

    if (!PyDict_Check(py_object)) {
        errorMessage = "a lookup table dict ({\"table_dim\": ..., \"row_labels\": ..., \"data\": ...}) is needed, but it got " +
                       gspy::TypeName(py_object) + ".";
        return false;
    }

    PyObject* py_dim = PyDict_GetItemString(py_object, "table_dim");
    if (!py_dim) {
        errorMessage = "the table dict has no \"table_dim\" key (1, 2 or 3).";
        return false;
    }
    long table_dim = PyLong_Check(py_dim) ? PyLong_AsLong(py_dim) : -1;
    PyErr_Clear();
    if (table_dim < 1 || table_dim > 3) {
        errorMessage = "\"table_dim\" must be 1, 2 or 3.";
        return false;
    }

    gspy::Float64Array rows, cols, layers, data;
    if (!get_table_array(py_object, "row_labels", rows, errorMessage)) return false;
    if (table_dim >= 2 && !get_table_array(py_object, "col_labels", cols, errorMessage)) return false;
    if (table_dim == 3 && !get_table_array(py_object, "layer_labels", layers, errorMessage)) return false;
    if (!get_table_array(py_object, "data", data, errorMessage)) return false;

    const Py_ssize_t num_rows = rows.size;
    const Py_ssize_t num_cols = table_dim >= 2 ? cols.size : 1;
    const Py_ssize_t num_layers = table_dim == 3 ? layers.size : 1;

    // "data" must hold one value per label combination, in (rows, cols, layers) order.
    std::vector<Py_ssize_t> want = { num_rows };
    if (table_dim >= 2) want.push_back(num_cols);
    if (table_dim == 3) want.push_back(num_layers);
    if (num_rows < 1 || num_cols < 1 || num_layers < 1) {
        errorMessage = "table labels must not be empty.";
        return false;
    }
    if (data.size != num_rows * num_cols * num_layers || !gspy::SameShapeIgnoringOnes(data.shape, want)) {
        errorMessage = "table \"data\" must have shape " + gspy::ShapeText(want) + " to match the labels, but it has shape " +
                       gspy::ShapeText(data.shape) + ".";
        return false;
    }

    // Room GoldSim reserved for this output: "max_elements" doubles.
    const long long needed = 1 + table_dim + num_rows + (table_dim >= 2 ? num_cols : 0) + (table_dim == 3 ? num_layers : 0) + data.size;
    const long long max_elements = config.value("max_elements", 1LL);
    if (needed > max_elements) {
        errorMessage = "this " + std::to_string(table_dim) + "-D table needs " + std::to_string(needed) +
                       " values, more than \"max_elements\": " + std::to_string(max_elements) + ". Raise max_elements in the configuration.";
        return false;
    }

    *current_outarg_pointer++ = static_cast<double>(table_dim);
    *current_outarg_pointer++ = static_cast<double>(num_rows);
    if (table_dim >= 2) *current_outarg_pointer++ = static_cast<double>(num_cols);
    if (table_dim == 3) *current_outarg_pointer++ = static_cast<double>(num_layers);

    memcpy(current_outarg_pointer, rows.data(), num_rows * sizeof(double));
    current_outarg_pointer += num_rows;
    if (table_dim >= 2) {
        memcpy(current_outarg_pointer, cols.data(), num_cols * sizeof(double));
        current_outarg_pointer += num_cols;
    }
    if (table_dim == 3) {
        memcpy(current_outarg_pointer, layers.data(), num_layers * sizeof(double));
        current_outarg_pointer += num_layers;
    }

    if (table_dim < 3) {
        memcpy(current_outarg_pointer, data.data(), data.size * sizeof(double));
        current_outarg_pointer += data.size;
    }
    else {
        // GoldSim expects layer-major order (all rows/cols of layer 0, then layer 1, ...);
        // the NumPy array is (row, col, layer) in C order.
        const double* data_ptr = data.data();
        for (Py_ssize_t layer = 0; layer < num_layers; ++layer)
            for (Py_ssize_t row = 0; row < num_rows; ++row)
                for (Py_ssize_t col = 0; col < num_cols; ++col)
                    *current_outarg_pointer++ = data_ptr[row * num_cols * num_layers + col * num_layers + layer];
    }
    LogDebug("  Wrote " + std::to_string(table_dim) + "-D table: " + std::to_string(num_rows) + " rows, " + std::to_string(num_cols) +
             " cols, " + std::to_string(num_layers) + " layers.");
    return true;
}
