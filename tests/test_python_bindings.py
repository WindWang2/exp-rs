#!/usr/bin/env python3
"""Tests for sicnu_operators pybind11 module (cv::Mat/ndarray zero-copy)."""
import os
import sys
import unittest

import numpy as np

# The C++ extension module is staged next to the test runner under ../lib.
script_dir = os.path.dirname(os.path.abspath(__file__))
for d in [
    os.path.abspath(os.path.join(script_dir, "..", "lib")),
    os.path.abspath(os.path.join(script_dir, "..", "build", "src", "operators")),
    os.path.abspath(os.path.join(script_dir, "..", "build", "lib")),
]:
    if os.path.isdir(d) and d not in sys.path:
        sys.path.insert(0, d)

try:
    import _sicnu_operators as so
except ImportError:
    try:
        import sicnu_operators as so
    except ImportError:
        so = None


class TestOperatorRegistry(unittest.TestCase):
    def setUp(self):
        if so is None:
            self.skipTest("sicnu_operators Python extension not available")

    def test_list_operators(self):
        names = so.list_operators()
        self.assertIn("opencv:gaussian_blur", names)
        self.assertIn("opencv:sobel", names)

    def test_operator_schema(self):
        schema = so.operator_schema("opencv:gaussian_blur")
        self.assertIn("properties", schema)
        self.assertIn("input", schema["properties"])
        self.assertEqual(schema["properties"]["kernelSize"]["default"], 5)

    def test_operator_metadata(self):
        meta = so.operator_metadata("opencv:gaussian_blur")
        self.assertEqual(meta["group"], "opencv-filter")


class TestMatNdarrayRoundtrip(unittest.TestCase):
    def setUp(self):
        if so is None:
            self.skipTest("sicnu_operators Python extension not available")

    def test_ndarray_to_cv_mat_and_back_is_zero_copy(self):
        arr = np.arange(16, dtype=np.uint8).reshape(4, 4)

        # ndarray -> cv::Mat (zero-copy)
        mat = so.to_cv_mat(arr)
        self.assertEqual(mat.shape, (4, 4))
        self.assertEqual(mat.dtype, np.uint8)
        self.assertEqual(mat[1, 2], arr[1, 2])

        # Modify numpy array and verify cv::Mat sees the change.
        arr[1, 2] = 99
        self.assertEqual(mat[1, 2], 99)

        # cv::Mat -> ndarray (zero-copy)
        out = so.to_numpy(mat)
        self.assertEqual(out.shape, (4, 4))
        self.assertEqual(out.dtype, np.uint8)
        self.assertEqual(out[1, 2], 99)

        # Modify cv::Mat view and verify ndarray sees the change.
        mat[0, 0] = 42
        self.assertEqual(out[0, 0], 42)

    def test_gaussian_blur_on_ndarray(self):
        # Non-square fixture (16x24): a row/column swap cannot hide behind a
        # symmetric shape, and the vertical step edge must stay vertical.
        arr = np.zeros((16, 24), dtype=np.uint8)
        arr[:, :12] = 50
        arr[:, 12:] = 200

        out = so.gaussian_blur(arr, 3, 1.0)
        self.assertEqual(out.shape, (16, 24))
        self.assertEqual(out.dtype, np.uint8)

        # The filter must actually run: an identity passthrough fails here.
        self.assertFalse(np.array_equal(out, arr))

        # The columns straddling the step are smoothed strictly into the open
        # interval (50, 200) — a no-op leaves them exactly at the endpoints.
        self.assertTrue(np.all(out[:, 11] > 50))
        self.assertTrue(np.all(out[:, 11] < 200))
        self.assertTrue(np.all(out[:, 12] > 50))
        self.assertTrue(np.all(out[:, 12] < 200))

        # Far from the edge the plateaus survive unchanged, and the smoothed
        # edge stays VERTICAL (uniform down every row): a transposed filter
        # would leave row-varying values in the edge columns instead.
        self.assertTrue(np.all(out[:, 2] == 50))
        self.assertTrue(np.all(out[:, 21] == 200))
        for column in (11, 12):
            self.assertTrue(np.all(out[:, column] == out[0, column]))

    def test_sobel_on_ndarray(self):
        arr = np.zeros((16, 24), dtype=np.uint8)
        arr[:, :12] = 50
        arr[:, 12:] = 200

        out = so.sobel(arr, 1, 0, 3)
        self.assertEqual(out.shape, (16, 24))

        # dx=1/dy=0 responds ONLY at the vertical step: the flat plateaus are
        # exactly zero and the edge columns are non-zero — an all-zero (or
        # all-nonzero) output fails, as does a y-derivative swap (the plateaus
        # would be uniformly zero everywhere, including the edge columns).
        self.assertTrue(np.all(out[:, 2] == 0))
        self.assertTrue(np.all(out[:, 21] == 0))
        edge_response = np.abs(out[:, 11].astype(np.int32)) + np.abs(out[:, 12].astype(np.int32))
        self.assertTrue(np.all(edge_response > 0))
        # Row uniformity down the edge columns pins the derivative axis.
        for column in (11, 12):
            self.assertTrue(np.all(out[:, column] == out[0, column]))


class TestRunOperator(unittest.TestCase):
    def setUp(self):
        if so is None:
            self.skipTest("sicnu_operators Python extension not available")

    def test_run_opencv_gaussian_blur(self):
        import tempfile

        with tempfile.TemporaryDirectory() as tmpdir:
            input_path = os.path.join(tmpdir, "in.tif")
            output_path = os.path.join(tmpdir, "out.tif")

            # Create a simple GeoTIFF via GDAL Python bindings if available.
            try:
                from osgeo import gdal
            except ImportError:
                self.skipTest("GDAL Python bindings not available")

            drv = gdal.GetDriverByName("GTiff")
            ds = drv.Create(input_path, 16, 16, 1, gdal.GDT_Float32)
            band = ds.GetRasterBand(1)
            data = np.full((16, 16), 100.0, dtype=np.float32)
            data[:, 8:] = 200.0
            band.WriteArray(data)
            ds.SetGeoTransform([0.0, 1.0, 0.0, 0.0, 0.0, -1.0])
            ds.SetProjection(
                'GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],'
                'PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]]'
            )
            ds = None

            result = so.run_operator(
                "opencv:gaussian_blur",
                {"input": input_path, "output": output_path, "kernelSize": 5, "sigma": 1.0},
            )
            self.assertEqual(result["output"], output_path)
            self.assertTrue(os.path.exists(output_path))


if __name__ == "__main__":
    unittest.main()
