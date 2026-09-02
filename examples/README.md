# GSPy Examples

A collection of clean, streamlined examples demonstrating the GoldSim-Python bridge (**GSPy**).

---

## Quick Setup (One-Time)

1. **Install Python**: Install **Python 3.14 (64-bit)** from [python.org](https://www.python.org/downloads/) or your company software portal.
2. **Install NumPy**: Open Command Prompt/PowerShell:
   ```bash
   pip install numpy
   ```
3. **Configure `gspy.json`**: In each example's `gspy.json`, set `python_path` to your Python folder:
   ```json
   "python_path": "C:\\Users\\<YourUsername>\\AppData\\Local\\Programs\\Python\\Python314"
   ```
4. **Run GoldSim**: Open the `.gsm` file in GoldSim and click **Run**.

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

Every model folder only needs 4 files:
```
Your_Model_Folder/
├── Your_Model.gsm       # GoldSim model file
├── gspy.dll             # GSPy bridge DLL
├── gspy.json            # Configuration mapping inputs/outputs and python_path
└── your_script.py       # Python calculations
```
