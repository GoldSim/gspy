# Comprehensive Time Series Example

A concise 10-row demonstration of all **Time Series** capabilities in **GSPy**.

---

## What This Example Demonstrates

1. **Dimensionality**: Scalar (`1D`), Vector (`3 catchments`), and Matrix (`3 catchments x 2 elevation bands`).
2. **Time Basis**: **Calendar Dates** (timestamps in Julian seconds) vs **Elapsed Time** (days `0`–`9`).
3. **Representation Types**:
   - `data_type = 0`: **Instantaneous** (interpolated)
   - `data_type = 1`: **Constant over next** (step forward)
   - `data_type = 2`: **Change over next** (delta)
   - `data_type = 3`: **Discrete pulse** (impulse step)
   - `data_type = 4`: **Constant over previous** (step backward)

> **Inputs vs. Outputs Note:**
> * **Inputs:** `time_basis` and `data_type` are passed automatically by GoldSim at runtime inside `args[i]["time_basis"]` and `args[i]["data_type"]`, so they do not need to be configured in `gspy.json`.
> * **Outputs:** `max_points`, `time_basis`, and `data_type` are configured in `gspy.json` so GoldSim can pre-allocate memory and format the output header.

---

## Files in this Folder

| File | Purpose |
| :--- | :--- |
| **`time_series_comp.gsm`** | GoldSim model demonstrating the Time Series elements |
| **`gspy.dll`** | GSPy DLL bridge |
| **`gspy.json`** | Input/output schema and Python configuration |
| **`timeseries_handler.py`** | Python function executing the transformations |
| **`verify_goldsim_results.py`** | Automated script to mathematically verify exported results |

---

## 10-Row Input Data (Copy-Paste for GoldSim)

### 1. Scalar Streamflow (`Scalar_Calendar_Input`)
* **Time Basis**: Calendar Dates (Daily from `1/1/1970` to `1/10/1970`) | **Units**: `m3/s` | **Type**: Constant next

| Date | Streamflow (m3/s) |
| :--- | :---: |
| 1/1/1970 | 1.0 |
| 1/2/1970 | 3.0 |
| 1/3/1970 | 0.0 |
| 1/4/1970 | 5.0 |
| 1/5/1970 | 5.5 |
| 1/6/1970 | 5.6 |
| 1/7/1970 | 5.9 |
| 1/8/1970 | 7.9 |
| 1/9/1970 | 3.3 |
| 1/10/1970 | 2.0 |

---

### 2. Vector Temperature (`Vector_Elapsed_Input`)
* **Time Basis**: Elapsed Time (Days `0` to `9`) | **Units**: `degC` | **Type**: Instantaneous

| Day | Catchment 1 (°C) | Catchment 2 (°C) | Catchment 3 (°C) |
| :---: | :---: | :---: | :---: |
| 0 | 1.0 | 1.46 | 2.25 |
| 1 | 3.0 | 3.60 | 4.53 |
| 2 | 0.0 | 0.56 | 1.51 |
| 3 | 5.0 | 5.10 | 5.36 |
| 4 | 5.5 | 5.95 | 6.46 |
| 5 | 5.6 | 6.56 | 6.61 |
| 6 | 5.9 | 6.57 | 6.87 |
| 7 | 7.9 | 8.89 | 9.39 |
| 8 | 3.3 | 4.14 | 5.10 |
| 9 | 2.0 | 2.38 | 2.92 |

---

## Verifying Results

After running the model in GoldSim and exporting to `ts_comp_results.txt`, run:
```powershell
python verify_goldsim_results.py
```
