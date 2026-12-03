#pragma once
// Small helpers shared by the marshalling code: reading Python exceptions into messages, and
// turning whatever a script returns into a checked, contiguous float64 buffer.
// Include after <Python.h>. Uses only the Python C API (no NumPy C API), so it works in any file.

#include <string>
#include <vector>
#include <sstream>

namespace gspy {

// Python type name of an object, e.g. "NoneType", "list", "ndarray".
inline std::string TypeName(PyObject* obj) {
    if (obj == nullptr) return "NULL";
    return Py_TYPE(obj)->tp_name ? Py_TYPE(obj)->tp_name : "object";
}

inline std::string ToUtf8(PyObject* str) {
    if (str == nullptr) return "";
    const char* s = PyUnicode_AsUTF8(str);
    if (s == nullptr) { PyErr_Clear(); return ""; }
    return s;
}

// Takes the pending Python exception (if any) and clears it.
// Returns a one-line summary such as "ZeroDivisionError: float division by zero (s.py, line 2)";
// the full traceback is stored in *full_traceback when given.
inline std::string FetchPythonError(std::string* full_traceback = nullptr) {
    if (!PyErr_Occurred()) return "";
    PyObject *type = nullptr, *value = nullptr, *tb = nullptr;
    PyErr_Fetch(&type, &value, &tb);
    PyErr_NormalizeException(&type, &value, &tb);
    if (value != nullptr && tb != nullptr) PyException_SetTraceback(value, tb);

    std::string summary = "Python error";
    if (type != nullptr) {
        PyObject* name = PyObject_GetAttrString(type, "__name__");
        summary = name ? ToUtf8(name) : "Exception";
        Py_XDECREF(name);
        PyErr_Clear();
    }
    if (value != nullptr) {
        PyObject* text = PyObject_Str(value);
        std::string msg = ToUtf8(text);
        Py_XDECREF(text);
        PyErr_Clear();
        if (!msg.empty()) summary += ": " + msg;
    }

    PyObject* traceback = PyImport_ImportModule("traceback");
    if (traceback != nullptr && tb != nullptr) {
        // Where it happened: the last frame of the traceback ("s.py, line 2").
        PyObject* frames = PyObject_CallMethod(traceback, "extract_tb", "O", tb);
        if (frames != nullptr && PyList_Check(frames) && PyList_Size(frames) > 0) {
            PyObject* last = PyList_GetItem(frames, PyList_Size(frames) - 1);  // borrowed
            PyObject* file = PyObject_GetAttrString(last, "filename");
            PyObject* line = PyObject_GetAttrString(last, "lineno");
            std::string f = ToUtf8(file);
            size_t slash = f.find_last_of("\\/");
            if (slash != std::string::npos) f = f.substr(slash + 1);
            if (!f.empty() && line != nullptr && PyLong_Check(line)) {
                summary += " (" + f + ", line " + std::to_string(PyLong_AsLong(line)) + ")";
            }
            Py_XDECREF(file);
            Py_XDECREF(line);
        }
        Py_XDECREF(frames);
        PyErr_Clear();
    }
    if (full_traceback != nullptr) {
        *full_traceback = summary;
        if (traceback != nullptr && type != nullptr) {
            PyObject* lines = PyObject_CallMethod(traceback, "format_exception", "OOO",
                                                  type, value ? value : Py_None, tb ? tb : Py_None);
            if (lines != nullptr) {
                PyObject* empty = PyUnicode_FromString("");
                PyObject* joined = empty ? PyUnicode_Join(empty, lines) : nullptr;
                std::string text = ToUtf8(joined);
                if (!text.empty()) *full_traceback = text;
                Py_XDECREF(joined);
                Py_XDECREF(empty);
                Py_DECREF(lines);
            }
            PyErr_Clear();
        }
    }
    Py_XDECREF(traceback);
    Py_XDECREF(type);
    Py_XDECREF(value);
    Py_XDECREF(tb);
    PyErr_Clear();
    return summary;
}

// A returned value converted to a C-contiguous float64 array, with its shape.
struct Float64Array {
    PyObject* array = nullptr;   // owned reference to the numpy array
    Py_buffer view{};
    bool has_view = false;
    std::vector<Py_ssize_t> shape;
    Py_ssize_t size = 0;
    const double* data() const { return static_cast<const double*>(view.buf); }
    Float64Array() = default;
    Float64Array(const Float64Array&) = delete;
    Float64Array& operator=(const Float64Array&) = delete;
    ~Float64Array() {
        if (has_view) PyBuffer_Release(&view);
        Py_XDECREF(array);
    }
};

inline std::string ShapeText(const std::vector<Py_ssize_t>& shape) {
    std::ostringstream s;
    s << "(";
    for (size_t i = 0; i < shape.size(); ++i) s << (i ? ", " : "") << shape[i];
    if (shape.size() == 1) s << ",";
    s << ")";
    return s.str();
}

// Converts obj (number, list, tuple or NumPy array of numbers) to float64.
// Fails, with a message saying what was received, for None, text, dicts, and arrays of
// non-numeric values (which NumPy would otherwise turn into NaN or garbage).
inline bool ToFloat64Array(PyObject* obj, Float64Array& out, std::string& error) {
    if (obj == nullptr || obj == Py_None) {
        error = "got None";
        return false;
    }
    if (PyUnicode_Check(obj) || PyBytes_Check(obj) || PyDict_Check(obj)) {
        error = "got " + TypeName(obj);
        return false;
    }
    PyObject* np = PyImport_ImportModule("numpy");
    if (np == nullptr) { error = "NumPy is not available: " + FetchPythonError(); return false; }
    PyObject* arr = PyObject_CallMethod(np, "asarray", "O", obj);
    if (arr == nullptr) {
        error = "could not read " + TypeName(obj) + " as numbers: " + FetchPythonError();
        Py_DECREF(np);
        return false;
    }
    // dtype.kind: b(ool), i(nt), u(nsigned), f(loat) are numbers; O(bject), U/S (text) etc. are not.
    PyObject* dtype = PyObject_GetAttrString(arr, "dtype");
    PyObject* kind = dtype ? PyObject_GetAttrString(dtype, "kind") : nullptr;
    std::string k = ToUtf8(kind);
    std::string dtype_text;
    { PyObject* s = dtype ? PyObject_Str(dtype) : nullptr; dtype_text = ToUtf8(s); Py_XDECREF(s); }
    Py_XDECREF(kind);
    Py_XDECREF(dtype);
    PyErr_Clear();
    if (k.empty() || std::string("biuf").find(k[0]) == std::string::npos) {
        error = "got " + TypeName(obj) + " with " + (dtype_text.empty() ? "non-numeric" : dtype_text) +
                " values (numbers are needed; None or text in a list gives this)";
        Py_DECREF(arr);
        Py_DECREF(np);
        return false;
    }
    PyObject* f64 = PyObject_CallMethod(np, "ascontiguousarray", "Os", arr, "float64");
    Py_DECREF(arr);
    Py_DECREF(np);
    if (f64 == nullptr) { error = "could not convert to float64: " + FetchPythonError(); return false; }
    out.array = f64;
    if (PyObject_GetBuffer(f64, &out.view, PyBUF_C_CONTIGUOUS | PyBUF_FORMAT) != 0) {
        error = "could not read the array buffer: " + FetchPythonError();
        return false;
    }
    out.has_view = true;
    out.size = out.view.len / static_cast<Py_ssize_t>(sizeof(double));
    for (int i = 0; i < out.view.ndim; ++i) out.shape.push_back(out.view.shape ? out.view.shape[i] : out.size);
    return true;
}

// True when shape equals expected once length-1 axes are ignored, e.g. (3, 1) matches (3,).
inline bool SameShapeIgnoringOnes(const std::vector<Py_ssize_t>& shape, const std::vector<Py_ssize_t>& expected) {
    std::vector<Py_ssize_t> a, b;
    for (auto n : shape) if (n != 1) a.push_back(n);
    for (auto n : expected) if (n != 1) b.push_back(n);
    return a == b;
}

}  // namespace gspy
