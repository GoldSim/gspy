# GSPy Examples

A collection of clean, streamlined examples demonstrating the GoldSim-Python bridge (**GSPy**).

---

## Quick Setup

**With the portable release (nothing to install):** extract `gspy_v1.9.2_portable.zip`, open any `.gsm` in GoldSim 15 and click **Run**. Each example folder already contains `gspy.dll` and `gspy_core.dll`, and its `gspy.json` uses the bundled Python with `"python_path": "../../python_runtime"`. Keep the folder layout as it is.

**From a clone of this repository:** the DLLs and `python_runtime/` are not in git. Either run `tools\make_release.ps1` (see the top-level README), or:
1. Build `GSPy.sln` (Release, x64) and copy `x64\Release\Loader\gspy.dll` and `x64\Release\GSPy_Release_314.dll` (renamed to `gspy_core.dll`) into the example folder.
2. In the example's `gspy.json`, set `python_path` to a 64-bit Python 3.14 that has NumPy, e.g. `"C:\Users\<YourUsername>\AppData\Local\Programs\Python\Python314"`.

---

## Examples Catalog

| Example | Focus | What It Demonstrates |
| :--- | :--- | :--- |
| [**01_simple_scalar**](./01_simple_scalar) | Scalar In $\to$ Scalar Out | Basic input/output linkage. |
| [**02_lookup_tables**](./02_lookup_tables) | 1D, 2D, 3D Tables | Passing and modifying GoldSim Lookup Table elements. |
| [**03_mixed_data_types**](./03_mixed_data_types) | Mixed Interfaces | Combining scalars, vectors, matrices, and time series in one call. |
| [**04_error_handling**](./04_error_handling) | Error Trapping | Graceful warnings and GoldSim fatal error reporting (`gspy.error()`). |
| [**05_time_series**](./05_time_series) | Time Series Suite | 10-row demonstration of all representation types (`0`–`4`), calendar vs elapsed time, and automated verification. |

---

## Standard File Layout in Any Model Folder

Every model folder needs 5 files:
```
Your_Model_Folder/
├── Your_Model.gsm       # GoldSim model: External element with DLL gspy.dll, function GSPy, "Run in separate process" on
├── gspy.dll             # GSPy loader (finds Python from python_path, then loads gspy_core.dll)
├── gspy_core.dll        # GSPy bridge
├── gspy.json            # python_path, script_path, function_name, inputs/outputs in Interface-tab order
└── your_script.py       # Python calculations
```

To put several External elements in one folder, copy the loader under other names (`pump.dll`, `tank.dll`): each reads its own JSON (`pump.json`, `tank.json`), and they share `gspy_core.dll`.
