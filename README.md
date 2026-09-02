# GSPy: The GoldSim-Python Bridge (v1.9.0)

**GSPy** is a high-performance 64-bit C++ bridge connecting **GoldSim** simulation models with **Python**.

---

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
* **`gspy.dll`** (The GSPy bridge DLL)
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

### 3. Run in GoldSim
Open your `.gsm` model in GoldSim and click **Run**.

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

## License & Contributing
GSPy is open-source under the MIT License. See [CONTRIBUTING.md](./docs/CONTRIBUTING.md) for development details.
