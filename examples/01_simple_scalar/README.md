# Simple Scalar Example

A minimal example demonstrating a single scalar input transformed into a scalar output with engineering units.

---

## What It Does
1. Receives `input_scalar` in **`°C`** from GoldSim.
2. Multiplies the value by `2.0` in Python.
3. Returns `output_scalar` in **`mm`** to GoldSim.

---

## Files in this Folder

| File | Description |
| :--- | :--- |
| **`Simple DLL Test.gsm`** | GoldSim model with an External Element calling Python |
| **`gspy.dll`** | GSPy bridge DLL |
| **`gspy.json`** | Configuration linking `scalar to scalar.py` |
| **`scalar to scalar.py`** | Python function executing the calculation |

---

## How to Run
1. Ensure `python_path` in `gspy.json` points to your Python 3.14 installation.
2. Open `Simple DLL Test.gsm` in GoldSim.
3. Click **Run** and view results.
