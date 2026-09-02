# Error Handling Example

Demonstrates robust error handling, exception trapping, and GoldSim fatal error reporting with **GSPy**.

---

## What This Example Demonstrates

1. **Graceful Warning Handling (`gspy.log`)**:
   - For non-critical conditions (e.g. `input == 0`), log a warning message to `gspy_log.txt` using `gspy.log("Warning: ...", 1)` and continue simulation.
2. **Fatal Error Reporting (`gspy.error`)**:
   - For critical conditions or validation failures (e.g. `input < 0`), call `gspy.error("Invalid input: ...")`.
   - GoldSim halts the simulation and displays the exact error message in the **Fatal Error dialog window**.
3. **Full Traceback Logging (`traceback.format_exc()`)**:
   - Uncaught Python exceptions log the complete multi-line stack trace with line numbers to `gspy_log.txt` for fast troubleshooting.

---

## Standard Python Error Handling Pattern

Use this template in your Python functions:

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
        # Step 1: Write full multi-line traceback to log file
        gspy.log(f"Error in process_data:\n{traceback.format_exc()}", 0)
        
        # Step 2: Send clean, informative summary to GoldSim dialog
        gspy.error(f"{type(e).__name__}: {str(e)}")
        
        # Step 3: Return dummy values matching your output count
        return (0.0,)
```

---

## Files in this Folder

| File | Description |
| :--- | :--- |
| **`GoldSim Error Handling.gsm`** | GoldSim model demonstrating warning vs fatal error behavior |
| **`gspy.dll`** | GSPy bridge DLL |
| **`gspy.json`** | Configuration linking `error_demo.py` |
| **`error_demo.py`** | Python script with structured `try/except` and `gspy.error()` calls |
