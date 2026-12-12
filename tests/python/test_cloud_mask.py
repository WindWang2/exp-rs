"""Unit tests for isolated Python Fmask / s2cloudless cloud masking operators."""

from __future__ import annotations

import pathlib
import sys
import unittest

import numpy as np

SDK_ROOT = pathlib.Path(__file__).resolve().parents[2] / "src" / "python" / "sdk"
if str(SDK_ROOT) not in sys.path:
    sys.path.insert(0, str(SDK_ROOT))

from exprs import cloud_mask  # noqa: E402
from exprs.plugin import OPERATORS  # noqa: E402


class TestCloudMaskOperators(unittest.TestCase):
    def _synthetic_scene(self) -> np.ndarray:
        """6-band (B, G, R, NIR, SWIR1, SWIR2) 16x16 TOA reflectance scene:
        - clear vegetation background
        - bright white cloud block at [2:6, 2:6]
        - dark cloud shadow adjacent at [6:9, 2:6]
        - NaN nodata pixel at (0, 0)
        """
        bands = np.zeros((6, 16, 16), dtype=np.float32)
        # Clear vegetation
        bands[0] = 0.05  # Blue
        bands[1] = 0.08  # Green
        bands[2] = 0.05  # Red
        bands[3] = 0.35  # NIR
        bands[4] = 0.18  # SWIR1
        bands[5] = 0.10  # SWIR2

        # Bright white cloud
        bands[:, 2:6, 2:6] = 0.85

        # Dark cloud shadow adjacent to cloud
        bands[:, 6:9, 2:6] = 0.02

        # NoData pixel
        bands[:, 0, 0] = np.nan
        return bands

    def test_operators_registered_in_plugin_registry(self) -> None:
        self.assertIn("py:cloud_mask_s2cloudless", OPERATORS)
        self.assertIn("py:cloud_mask_fmask", OPERATORS)

    def test_s2cloudless_detects_cloud_and_preserves_nodata(self) -> None:
        scene = self._synthetic_scene()
        mask, prob, engine = cloud_mask.compute_s2cloudless_mask(
            scene, threshold=0.4, dilation_size=0
        )
        self.assertIn(engine, ("s2cloudless", "spectral_fallback"))
        self.assertEqual(int(mask[0, 0]), cloud_mask.CLASS_NODATA)
        self.assertTrue(np.isnan(prob[0, 0]))
        self.assertTrue(np.all(mask[2:6, 2:6] == cloud_mask.CLASS_CLOUD))
        self.assertTrue(np.all(mask[10:15, 10:15] == cloud_mask.CLASS_CLEAR))

    def test_fmask_detects_cloud_and_adjacent_shadow(self) -> None:
        scene = self._synthetic_scene()
        mask, engine = cloud_mask.compute_fmask_mask(scene, shadow_dilation=3)
        self.assertEqual(engine, "spectral_fallback")
        self.assertEqual(int(mask[0, 0]), cloud_mask.CLASS_NODATA)
        self.assertTrue(np.all(mask[2:6, 2:6] == cloud_mask.CLASS_CLOUD))
        self.assertTrue(np.all(mask[6:9, 2:6] == cloud_mask.CLASS_SHADOW))
        self.assertTrue(np.all(mask[10:15, 10:15] == cloud_mask.CLASS_CLEAR))

    def test_finite_high_nodata_sentinel_does_not_rescale_valid_reflectance(self) -> None:
        scene = self._synthetic_scene()
        # Fill half of the scene with a high finite NoData sentinel (65535.0)
        scene[:, 10:, :] = 65535.0
        s2_mask, _, _ = cloud_mask.compute_s2cloudless_mask(scene, dilation_size=0, nodata=65535.0)
        fm_mask, _ = cloud_mask.compute_fmask_mask(scene, shadow_dilation=2, nodata=65535.0)
        self.assertTrue(np.all(s2_mask[2:6, 2:6] == cloud_mask.CLASS_CLOUD))
        self.assertTrue(np.all(s2_mask[10:, :] == cloud_mask.CLASS_NODATA))
        self.assertTrue(np.all(fm_mask[2:6, 2:6] == cloud_mask.CLASS_CLOUD))
        self.assertTrue(np.all(fm_mask[10:, :] == cloud_mask.CLASS_NODATA))


if __name__ == "__main__":
    unittest.main()
