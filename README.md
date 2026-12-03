# GSPy: The GoldSim-Python Bridge (v1.9.3)

**GSPy** is a high-performance 64-bit C++ bridge connecting **GoldSim** simulation models with **Python**.

---

## New in v1.9.3

* **Wrong Python? GoldSim says which.** When `python_path` points at a Python that the bridge cannot use, the
  loader now names the problem instead of only "Windows error 126":
  * another version: `this GSPy build needs Python 3.14 (python314.dll), but python_path (...) holds Python 3.12 (python312.dll)`;
  * a virtual environment: `python_path (...) is a virtual environment. Set python_path to the Python installation it was made from: C:\...\Python314`;
  * a 32-bit Python, or a missing Visual C++ runtime beside the Python DLL.
* **The log keeps the whole run.** With "Run in separate process", GoldSim and its DLL server each open
  `gspy_log.txt`; the second no longer wipes what the first wrote. A run that starts more than a minute after
  the last log entry still starts a fresh log, and each process adds a header with its start time and process id.

## New in v1.9.2

* **No more silent wrong results**: every value a script returns is checked against `gspy.json`. A wrong count, `None`, text, or an array of the wrong size or shape now stops the run with a message naming the output, e.g. `process_data() output 1 ("v"): shape (3,) (3 values) is needed, as in "dimensions", but it got shape (1,) (1 value).` In 1.9.1 such values reached GoldSim as `-1` or as stray memory. Integer arrays and plain lists are now converted correctly.
* **Python errors explained in GoldSim**: syntax errors, missing packages and uncaught exceptions show the actual Python error and line in GoldSim's dialog, e.g. `Could not load the Python script 'model.py': ModuleNotFoundError: No module named 'scipy' (model.py, line 3)`. The full traceback is written to `gspy_log.txt` (in 1.9.1 it was lost).
* **Configuration checked at start-up**: missing keys, unknown `type` values (e.g. `"scaler"`), bad `dimensions`, a missing script, and time series or table outputs without `max_points` / `max_elements` are reported by name.
* **Time series and lookup table outputs are bounds-checked** against `max_points` / `max_elements`, instead of writing past the space GoldSim reserved.
* **No pop-up message boxes**: Python setup problems are reported in GoldSim's dialog, so unattended runs cannot hang.

## New in v1.9.1

* **Zero-install now works on any PC**: `gspy.dll` is now a small loader that finds the Python in `python_path` itself, so the bundled `python_runtime/` is used even when Python is not installed or not on `PATH`. The bridge it loads is `gspy_core.dll`, which sits beside it.
* **No Visual C++ redistributable needed**: both DLLs use only DLLs that are part of Windows (plus the Python in `python_path`).
* **Release built from source**: the release zip is now produced by `tools/make_release.ps1`, so `gspy.error()` messages reach GoldSim's error dialog (the v1.9.0 zip's DLL showed only "Unknown exception!").
* **Clear setup errors in GoldSim**: a wrong `python_path` or a missing file is reported in GoldSim's error dialog, e.g. `GSPy loader: python_path folder not found: ...`.
* **Several models per folder**: rename the loader (e.g. `pump.dll`) and it reads `pump.json`; otherwise it reads `gspy.json`.

See [CHANGELOG](./docs/CHANGELOG.md) for details.

## New in v1.9.0

* **Native GoldSim Error Dialogs (`gspy.error`)**: Exception descriptions display in the GoldSim Fatal Error dialog window rather than generic error codes.
* **Monte Carlo In-Memory Persistence**: Python runtime, modules, and functions are kept in memory across realizations.
* **Bundled Portable Python Runtime**: Includes a self-contained, zero-install Python runtime (`python_runtime/`) so models run out-of-the-box on any Windows machine without installing Python or NumPy.
* **Comprehensive Time Series Engine**: Full bidirectional support for all 5 Time Series representation types across Scalars, Vectors, and Matrices with Calendar and Elapsed time bases.
* **Streamlined Logging**: Removed redundant statements.

---

## Quick Setup (Zero-Install)

When using the portable `python_runtime` bundled with GSPy, no Python installation is required on your computer.

### 1. Place Model Files
Place the following files in the folder alongside your GoldSim model (`YourModel.gsm`):
* **`gspy.dll`** (The GSPy loader: the DLL the GoldSim External element points to)
* **`gspy_core.dll`** (The GSPy bridge, loaded by `gspy.dll`)
* **`gspy.json`** (Interface configuration)
* **`your_script.py`** (Your Python script)
* **`python_runtime/`** (The bundled portable runtime folder, or relative path to it)

### 2. Configure `gspy.json`
Set `python_path` to point to the portable runtime folder:
```json
{
  "python_path": "./python_runtime",
  "script_path": "your_script.py",
  "function_name": "process_data",
  "log_level": 2,
  "inputs": [
    { "name": "inflow", "type": "scalar", "dimensions": [] }
  ],
  "outputs": [
    { "name": "outflow", "type": "scalar", "dimensions": [] }
  ]
}
```

`python_path` can be relative; it is resolved against the folder that holds `gspy.dll`. The examples use `"../../python_runtime"`, the runtime at the top of the release folder.

### 3. Run in GoldSim
In the External element, set the DLL to `gspy.dll`, the function to `GSPy`, and turn on **Run in separate process**. Then click **Run**.

Problems such as a wrong `python_path` appear in GoldSim's error dialog; details are in `gspy_log.txt` beside the DLL.

---

### Alternative: Using an Installed Python Environment

If you prefer to use your own local Python installation (e.g. for custom packages or development environments):

1. **Install Python & NumPy:** Install **Python 3.14 (64-bit)** (or Python 3.11) from [python.org](https://www.python.org/downloads/) and install NumPy:
   ```bash
   pip install numpy
   ```
2. **Point `python_path` to your installation:** In `gspy.json`, specify the absolute path to your Python folder:
   ```json
   {
     "python_path": "C:\\Users\\<YourUsername>\\AppData\\Local\\Programs\\Python\\Python314",
     "script_path": "your_script.py",
     "function_name": "process_data",
     "log_level": 2,
     ...
   }
   ```

---

## Standard Python Error Handling Pattern

To ensure errors appear directly in the **GoldSim Fatal Error dialog** rather than generic error codes:

```python
import traceback
import gspy

def process_data(*args):
    try:
        input_value = args[0]
        
        # 1. Input Validation
        if input_value < 0:
            raise ValueError(f"Input value must be non-negative, got {input_value}")
        
        # 2. Calculation
        result = input_value * 2.0
        return (result,)

    except Exception as e:
        # Step 1: Log full multi-line traceback to gspy_log.txt
        gspy.log(f"Error in process_data:\n{traceback.format_exc()}", 0)
        
        # Step 2: Show informative message in GoldSim dialog
        gspy.error(f"{type(e).__name__}: {str(e)}")
        
        # Step 3: Return dummy values matching output count
        return (0.0,)
```

---

## Time Series Exchange (Inputs vs. Outputs)

GSPy seamlessly handles GoldSim Time Series (scalars, vectors, and matrices):

* **Input Time Series (GoldSim $\to$ Python):**
  * GoldSim passes the time series along with its embedded format header.
  * In Python, inputs arrive as a dictionary containing:
    * `args[i]["timestamps"]`: 1D NumPy array of time values (Julian seconds for calendar, or days for elapsed).
    * `args[i]["data"]`: NumPy array of values (1D for scalar, 2D for vector, 3D for matrix).
    * `args[i]["time_basis"]`: `0.0` (elapsed) or `1.0` (calendar dates).
    * `args[i]["data_type"]`: `0` (instantaneous), `1` (constant next), `2` (change next), `3` (discrete pulse), `4` (constant prev).
  * *Note: `time_basis` and `data_type` are not needed in `gspy.json` for inputs because GoldSim provides them automatically.*

* **Output Time Series (Python $\to$ GoldSim):**
  * GoldSim pre-allocates result memory based on `max_points` in `gspy.json`.
  * In `gspy.json`, specify `max_points`, `time_basis` (`"calendar"` or `"elapsed"`), and `data_type` (`"constant"`, `"instantaneous"`, `"change"`, `"discrete"`, or `4`).
  * Python can return either a dictionary with `{"timestamps": ..., "data": ...}` or a raw NumPy array.

---

## Lookup Tables (1D, 2D, 3D)

Python can dynamically generate and return complete Lookup Table definitions:

```python
# Returning a 2D Lookup Table dictionary
table_2d = {
    "table_dim": 2,
    "row_labels": np.array([10.0, 20.0, 30.0]),
    "col_labels": np.array([1.0, 2.0]),
    "data": np.array([[100.0, 200.0], [150.0, 250.0], [180.0, 280.0]])
}
```
* **Coordinate labels & data:** Defined dynamically in Python and passed to GoldSim.
* **Interpolation & Extrapolation rules:** Configured directly on the GoldSim Lookup Table element dialog in your `.gsm` model.

---

## Logging Levels (`log_level` in `gspy.json`)

| Level | Name | Purpose |
| :---: | :--- | :--- |
| **`0`** | **ERROR** | Production speed (only logs critical failures). |
| **`1`** | **WARNING** | Logs cautionary warnings and unexpected inputs. |
| **`2`** | **INFO** *(Default)* | Standard operational logs (config loaded, calculation complete). |
| **`3`** | **DEBUG** | Diagnostic traces (array dimensions, tensor shapes, variable dumps). |

---

## Examples Catalog

Explore working examples in the [`examples/`](./examples) directory:

| Example | Focus | What It Demonstrates |
| :--- | :--- | :--- |
| [**01_simple_scalar**](./examples/01_simple_scalar) | Scalar $\to$ Scalar | Basic input/output linkage. |
| [**02_lookup_tables**](./examples/02_lookup_tables) | 1D, 2D, 3D Tables | Passing and modifying GoldSim Lookup Tables. |
| [**03_mixed_data_types**](./examples/03_mixed_data_types) | Mixed Interfaces | Combining scalars, vectors, matrices, and time series. |
| [**04_error_handling**](./examples/04_error_handling) | Error Trapping | Graceful warnings and GoldSim fatal error reporting (`gspy.error()`). |
| [**05_time_series**](./examples/05_time_series) | Time Series Suite | 10-row demonstration of all representation types (`0`–`4`), calendar vs elapsed time, and automated verification. |

---

## Building from Source

Open `GSPy.sln` in Visual Studio 2022 (Release, x64) with `PYTHON_3_14_HOME` set to a Python 3.14 that has NumPy. This builds the bridge (`x64/Release/GSPy_Release_314.dll`, released as `gspy_core.dll`) and the loader (`x64/Release/Loader/gspy.dll`). To build and package a release:

```powershell
powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -PythonRuntime <folder with portable Python 3.14 + NumPy>
```

See [docs/README.md](./docs/README.md) for the full reference.

---

## License & Contributing
GSPy is open-source under the MIT License. See [CONTRIBUTING.md](./docs/CONTRIBUTING.md) for development details.
