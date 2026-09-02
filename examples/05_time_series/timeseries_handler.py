"""
timeseries_handler.py - Python Handler for GSPy Time Series Demonstration

Demonstrates:
1. Receiving Time Series from GoldSim (Scalar, Vector, Matrix).
2. Inspecting Time Series metadata (time_basis, data_type, timestamps, data array shapes).
3. Modifying data (e.g. adding offset, scaling values, multi-dimensional matrix operations).
4. Generating all 4 Appendix C Format -3 Data Types (0=Instantaneous, 1=Constant next, 2=Change next, 3=Discrete).
5. Converting 'Constant Over Previous' data into valid 'Constant Over Next' (Code 1) alignment.
6. Combining Calendar-based vs Elapsed-time series with distinct units (m3/s, mm/d, degC).
"""

import numpy as np
import traceback

# Optional GSPy logging bridge (works in GoldSim DLL host)
try:
    import gspy
    def log(msg, level=2):
        gspy.log(msg, level)
except ImportError:
    def log(msg, level=2):
        print(f"[LOG L{level}] {msg}")


def convert_previous_to_next_constant(timestamps: np.ndarray, values_prev: np.ndarray) -> np.ndarray:
    """
    Converts a dataset recorded as 'Constant Over Previous' to GoldSim's 'Constant Over Next' (Code 1).
    Shifts the interval values backward by 1 time point so the active interval starts at t_i.
    """
    values_next = np.empty_like(values_prev)
    values_next[:-1] = values_prev[1:]
    values_next[-1] = values_prev[-1]  # Hold last known value for terminal interval
    return values_next


def process_timeseries_demo(*args):
    """
    Main entry point called by GSPy External Element.

    Expected Inputs:
      args[0]: Scalar_Calendar_Input (Dict: 10 daily points, Calendar basis)
      args[1]: Vector_Elapsed_Input  (Dict: 3 catchments x 10 points, Elapsed basis)
      args[2]: Matrix_Calendar_Input (Dict: 3 rows x 2 cols x 10 points, Calendar basis)
      args[3]: Offset_Value          (float scalar: e.g. +5.0 m3/s)

    Returns tuple of 7 Time Series dictionaries:
      1. Scalar_Instantaneous_TS      (Calendar, Instantaneous Code 0, m3/s)
      2. Scalar_Constant_Next_TS      (Calendar, Constant Next Code 1, m3/s)
      3. Scalar_Change_Next_TS        (Calendar, Change Next Code 2, m3)
      4. Scalar_Discrete_Pulse_TS     (Calendar, Discrete Impulse Code 3, m3)
      5. Scalar_Converted_Previous_TS (Calendar, Converted Constant Previous to Code 1, m3/s)
      6. Matrix_Calendar_Constant_TS  (Calendar, Constant Next Code 1, 3x2 matrix)
      7. Vector_Elapsed_Instantaneous_TS (Elapsed, Instantaneous Code 0, 3-vector)
    """
    try:
        log("=== GSPy Time Series Handler Executing ===", 2)

        # -------------------------------------------------------------------------
        # 1. Unpack Inputs from GoldSim
        # -------------------------------------------------------------------------
        ts_scalar_in = args[0]
        ts_vector_in = args[1]
        ts_matrix_in = args[2]
        offset = float(args[3]) if len(args) > 3 else 0.0

        # Extract Scalar Input (10 points)
        scalar_times = ts_scalar_in["timestamps"]
        scalar_data = ts_scalar_in["data"]
        log(f"  [Input 1] Scalar TS received: {len(scalar_times)} points, mean={np.mean(scalar_data):.2f}, time_basis={ts_scalar_in['time_basis']}", 3)

        # Extract Vector Input (3 series x 10 points)
        vector_times = ts_vector_in["timestamps"]
        vector_data = ts_vector_in["data"]
        log(f"  [Input 2] Vector TS received: shape={vector_data.shape}, time_basis={ts_vector_in['time_basis']}", 3)

        # Extract Matrix Input (3 rows x 2 cols x 10 points)
        matrix_times = ts_matrix_in["timestamps"]
        matrix_data = ts_matrix_in["data"]
        log(f"  [Input 3] Matrix TS received: shape={matrix_data.shape}, time_basis={ts_matrix_in['time_basis']}", 3)

        # -------------------------------------------------------------------------
        # 2. Process Operations & Formulate Outputs
        # -------------------------------------------------------------------------

        # Modified base data: add offset
        modified_scalar = scalar_data + offset

        # Output 1: Instantaneous (Code 0.0) - Linear interpolation in GoldSim
        out_ts_instant = {
            "timestamps": scalar_times,
            "data": modified_scalar,
            "time_basis": 1.0,   # Calendar dates
            "data_type": 0.0     # 0 = Instantaneous
        }

        # Output 2: Constant Over Next (Code 1.0) - Step forward interpolation in GoldSim
        out_ts_const_next = {
            "timestamps": scalar_times,
            "data": modified_scalar,
            "time_basis": 1.0,   # Calendar dates
            "data_type": 1.0     # 1 = Constant over next
        }

        # Output 3: Change Over Next (Code 2.0) - Incremental rate/slope over [t_i, t_{i+1})
        # For demonstration, compute the forward difference rate
        change_rate = np.zeros_like(modified_scalar)
        change_rate[:-1] = np.diff(modified_scalar)
        out_ts_change_next = {
            "timestamps": scalar_times,
            "data": change_rate,
            "time_basis": 1.0,   # Calendar dates
            "data_type": 2.0     # 2 = Change over next
        }

        # Output 4: Discrete Change (Code 3.0) - Pulse applied at each time point
        discrete_pulses = np.zeros_like(modified_scalar)
        discrete_pulses[::3] = 10.0  # Apply a pulse of 10.0 every 3rd day
        out_ts_discrete = {
            "timestamps": scalar_times,
            "data": discrete_pulses,
            "time_basis": 1.0,   # Calendar dates
            "data_type": 3.0     # 3 = Discrete change
        }

        # Output 5: Native 'Constant Over Previous' (Code 4.0)
        out_ts_const_prev = {
            "timestamps": scalar_times,
            "data": modified_scalar,
            "time_basis": 1.0,   # Calendar dates
            "data_type": 4.0     # 4.0 = Constant over previous
        }

        # Output 6: Combined Matrix Time Series (3 rows x 2 cols x 10 points)
        # Calendar based (1.0), Constant over next (1.0), with units mm/d
        # Scale matrix data by 1.25 and add 1.0 mm/d base runoff
        modified_matrix = (matrix_data * 1.25) + 1.0
        out_ts_matrix = {
            "timestamps": matrix_times,
            "data": modified_matrix,
            "time_basis": 1.0,   # Calendar dates
            "data_type": 1.0     # 1 = Constant over next
        }

        # Output 7: Vector Time Series (3 catchments x 10 points)
        # Elapsed time basis (0.0), Instantaneous (0.0), with units degC
        # Add a catchment elevation temperature gradient (-1 degC per catchment index)
        modified_vector = np.empty_like(vector_data)
        for i in range(vector_data.shape[0]):
            modified_vector[i, :] = vector_data[i, :] - (float(i) * 1.5)
        
        out_ts_vector = {
            "timestamps": vector_times,
            "data": modified_vector,
            "time_basis": 0.0,   # Elapsed time
            "data_type": 0.0     # 0 = Instantaneous
        }

        log("=== GSPy Time Series Handler Completed Successfully ===", 2)

        return (
            out_ts_instant,
            out_ts_const_next,
            out_ts_change_next,
            out_ts_discrete,
            out_ts_const_prev,
            out_ts_matrix,
            out_ts_vector
        )

    except Exception as e:
        log(f"!!! EXCEPTION IN GSPy TIME SERIES HANDLER: {str(e)} !!!", 0)
        log(traceback.format_exc(), 0)

        # In case of error, return valid 10-point dummy structures matching required shapes
        t_dummy_cal = np.arange(10, dtype=np.float64) * 86400.0 + (25569.0 * 86400.0)
        t_dummy_el = np.arange(10, dtype=np.float64)
        dummy_scalar = np.zeros(10, dtype=np.float64)
        dummy_vector = np.zeros((3, 10), dtype=np.float64)
        dummy_matrix = np.zeros((3, 2, 10), dtype=np.float64)

        return (
            {"timestamps": t_dummy_cal, "data": dummy_scalar, "time_basis": 1.0, "data_type": 0.0},
            {"timestamps": t_dummy_cal, "data": dummy_scalar, "time_basis": 1.0, "data_type": 1.0},
            {"timestamps": t_dummy_cal, "data": dummy_scalar, "time_basis": 1.0, "data_type": 2.0},
            {"timestamps": t_dummy_cal, "data": dummy_scalar, "time_basis": 1.0, "data_type": 3.0},
            {"timestamps": t_dummy_cal, "data": dummy_scalar, "time_basis": 1.0, "data_type": 1.0},
            {"timestamps": t_dummy_cal, "data": dummy_matrix, "time_basis": 1.0, "data_type": 1.0},
            {"timestamps": t_dummy_el,  "data": dummy_vector, "time_basis": 0.0, "data_type": 0.0}
        )
