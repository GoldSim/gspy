"""
test_timeseries_demo.py - Integration Test for Comprehensive Time Series Example

Validates:
1. 10-row dataset generation matching GoldSim input expectations.
2. Invocation of process_timeseries_demo handler.
3. Metadata checks (time_basis, data_type, dimensions, shapes).
4. Data integrity and transformation validation across all 7 outputs.
"""

import sys
import os
import unittest
import numpy as np

# Ensure local import works
CURRENT_DIR = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, CURRENT_DIR)

import timeseries_handler


class TestComprehensiveTimeSeries(unittest.TestCase):

    def setUp(self):
        # 10 Daily Time Points for Calendar Mode (Julian day seconds: 1970-01-01 to 1970-01-10)
        base_sec = 25569.0 * 86400.0  # Jan 1, 1970 00:00:00
        self.cal_timestamps = base_sec + (np.arange(10, dtype=np.float64) * 86400.0)

        # 10 Elapsed Time Points (Days: 0, 1, 2, ..., 9)
        self.elapsed_timestamps = np.arange(10, dtype=np.float64)

        # 1. Scalar Calendar Input (10 values of streamflow in m3/s)
        # e.g., hydrograph values
        self.scalar_data = np.array([5.2, 7.8, 12.5, 20.1, 18.4, 14.0, 10.2, 8.1, 6.5, 5.0], dtype=np.float64)
        self.scalar_in = {
            "timestamps": self.cal_timestamps,
            "data": self.scalar_data,
            "time_basis": 1.0,
            "data_type": 1.0
        }

        # 2. Vector Elapsed Input (3 catchments x 10 days of temperatures in degC)
        self.vector_data = np.array([
            [12.0, 13.5, 15.0, 16.2, 14.8, 13.0, 11.5, 10.0, 11.2, 12.8],  # Catchment 1
            [10.5, 12.0, 13.2, 14.5, 13.1, 11.5, 10.0,  8.5,  9.8, 11.0],  # Catchment 2
            [ 8.0,  9.5, 11.0, 12.0, 10.8,  9.2,  7.8,  6.5,  7.5,  9.0]   # Catchment 3
        ], dtype=np.float64)
        self.vector_in = {
            "timestamps": self.elapsed_timestamps,
            "data": self.vector_data,
            "time_basis": 0.0,
            "data_type": 0.0
        }

        # 3. Matrix Calendar Input (3 rows/catchments x 2 cols/bands x 10 days of precip in mm/d)
        self.matrix_data = np.zeros((3, 2, 10), dtype=np.float64)
        for r in range(3):
            for c in range(2):
                self.matrix_data[r, c, :] = np.array([0.0, 2.5, 10.0, 25.4, 15.2, 5.0, 0.0, 0.0, 1.2, 0.5]) * (1.0 + 0.1 * r + 0.2 * c)

        self.matrix_in = {
            "timestamps": self.cal_timestamps,
            "data": self.matrix_data,
            "time_basis": 1.0,
            "data_type": 1.0
        }

        self.offset = 5.0

    def test_all_outputs_structure_and_metadata(self):
        """Test that handler returns all 7 outputs with correct metadata, shape, and types."""
        outputs = timeseries_handler.process_timeseries_demo(
            self.scalar_in,
            self.vector_in,
            self.matrix_in,
            self.offset
        )

        self.assertEqual(len(outputs), 7, "Handler must return exactly 7 outputs.")

        out_inst, out_const, out_change, out_pulse, out_prev, out_mat, out_vec = outputs

        # Check Output 1: Instantaneous Scalar
        self.assertEqual(out_inst["data_type"], 0.0)
        self.assertEqual(out_inst["time_basis"], 1.0)
        self.assertEqual(out_inst["data"].shape, (10,))
        np.testing.assert_allclose(out_inst["data"], self.scalar_data + 5.0)

        # Check Output 2: Constant Next Scalar
        self.assertEqual(out_const["data_type"], 1.0)
        self.assertEqual(out_const["time_basis"], 1.0)
        self.assertEqual(out_const["data"].shape, (10,))
        np.testing.assert_allclose(out_const["data"], self.scalar_data + 5.0)

        # Check Output 3: Change Over Next Scalar
        self.assertEqual(out_change["data_type"], 2.0)
        self.assertEqual(out_change["time_basis"], 1.0)
        self.assertEqual(out_change["data"].shape, (10,))

        # Check Output 4: Discrete Pulse Scalar
        self.assertEqual(out_pulse["data_type"], 3.0)
        self.assertEqual(out_pulse["time_basis"], 1.0)
        self.assertEqual(out_pulse["data"].shape, (10,))
        self.assertEqual(out_pulse["data"][0], 10.0)

        # Check Output 5: Native Constant Previous Scalar (Code 4.0)
        self.assertEqual(out_prev["data_type"], 4.0)
        self.assertEqual(out_prev["time_basis"], 1.0)
        self.assertEqual(out_prev["data"].shape, (10,))
        np.testing.assert_allclose(out_prev["data"], self.scalar_data + 5.0)

        # Check Output 6: Matrix Calendar Constant Next (3x2x10)
        self.assertEqual(out_mat["data_type"], 1.0)
        self.assertEqual(out_mat["time_basis"], 1.0)
        self.assertEqual(out_mat["data"].shape, (3, 2, 10))
        np.testing.assert_allclose(out_mat["data"], (self.matrix_data * 1.25) + 1.0)

        # Check Output 7: Vector Elapsed Instantaneous (3x10)
        self.assertEqual(out_vec["data_type"], 0.0)
        self.assertEqual(out_vec["time_basis"], 0.0)
        self.assertEqual(out_vec["data"].shape, (3, 10))
        np.testing.assert_allclose(out_vec["data"][1, :], self.vector_data[1, :] - 1.5)

        print("\n[SUCCESS] All 7 Time Series outputs verified for 10-row dataset:")
        print("  - Output 1 (Scalar Instantaneous)     : Code 0, Calendar, shape=(10,)")
        print("  - Output 2 (Scalar Constant Next)     : Code 1, Calendar, shape=(10,)")
        print("  - Output 3 (Scalar Change Next)       : Code 2, Calendar, shape=(10,)")
        print("  - Output 4 (Scalar Discrete Impulse)  : Code 3, Calendar, shape=(10,)")
        print("  - Output 5 (Scalar Converted Prev)    : Code 4, Calendar, shape=(10,)")
        print("  - Output 6 (Matrix Constant Next)     : Code 1, Calendar, shape=(3, 2, 10)")
        print("  - Output 7 (Vector Instantaneous)     : Code 0, Elapsed,  shape=(3, 10)")


if __name__ == "__main__":
    unittest.main()
