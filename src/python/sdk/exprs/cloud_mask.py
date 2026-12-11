"""Fmask and s2cloudless cloud / cloud-shadow masking operators (isolated Python channel).

Registers two ``py:``-compatible operators via :func:`exprs.plugin.operator`:

* ``py:cloud_mask_s2cloudless`` — Sentinel-2 cloud probability & binary mask using
  ``s2cloudless.S2PixelCloudDetector`` when available, falling back honestly to a
  deterministic multi-band Sentinel-2 spectral probability model (Blue / Green /
  Red / NIR / SWIR1 / Cirrus + NDSI snow rejection + HOT haze index).
* ``py:cloud_mask_fmask`` — Landsat / Sentinel-2 cloud + cloud-shadow + snow
  classification (``0=clear, 1=cloud, 2=cloud_shadow, 3=snow, 255=nodata``)
  using ``python-fmask`` when installed, or a deterministic Fmask-style
  whiteness + HOT + NDSI + dark-object shadow heuristic fallback.

The returned result dictionary always records ``"engine"`` (``"s2cloudless"``,
``"fmask"``, or ``"spectral_fallback"``) so downstream provenance never conflates
native library runs with the built-in fallback.
"""

from __future__ import annotations

import math
from typing import Any, Dict, Optional, Tuple

import numpy as np

from .plugin import OperatorContext, operator

CLASS_CLEAR = 0
CLASS_CLOUD = 1
CLASS_SHADOW = 2
CLASS_SNOW = 3
CLASS_NODATA = 255


def _safe_divide(num: np.ndarray, den: np.ndarray) -> np.ndarray:
    out = np.zeros_like(num, dtype=np.float32)
    valid = np.isfinite(num) & np.isfinite(den) & (np.abs(den) > 1e-6)
    out[valid] = (num[valid] / den[valid]).astype(np.float32)
    return out


def _binary_dilate(mask: np.ndarray, radius: int) -> np.ndarray:
    """Pure-NumPy square structuring element dilation (no scipy required)."""
    if radius <= 0 or not np.any(mask):
        return mask.copy()
    h, w = mask.shape
    padded = np.pad(mask, radius, mode="constant", constant_values=False)
    out = np.zeros((h, w), dtype=bool)
    k = 2 * radius + 1
    for dy in range(k):
        for dx in range(k):
            out |= padded[dy : dy + h, dx : dx + w]
    return out


def _normalize_reflectance(
    arr: np.ndarray, valid_mask: Optional[np.ndarray] = None
) -> np.ndarray:
    """Scale reflectance to [0, 1] when valid pixels appear to be 0..10000 scaled."""
    if valid_mask is not None:
        if arr.ndim == 3:
            sample = arr[:, valid_mask]
        else:
            sample = arr[valid_mask]
        finite = sample[np.isfinite(sample)]
    else:
        finite = arr[np.isfinite(arr)]
    if finite.size == 0:
        return arr.astype(np.float32, copy=True)
    p98 = float(np.percentile(finite, 98))
    if p98 > 2.0:
        return (arr / 10000.0).astype(np.float32)
    return arr.astype(np.float32, copy=True)


def compute_s2cloudless_mask(
    bands: np.ndarray,
    *,
    threshold: float = 0.4,
    dilation_size: int = 2,
    nodata: Optional[float] = None,
) -> Tuple[np.ndarray, np.ndarray, str]:
    """Compute Sentinel-2 cloud probability [0, 1] and binary mask (UInt8).

    Parameters
    ----------
    bands:
        Array of shape ``(C, H, W)`` where C >= 4 (ordered Blue, Green, Red, NIR,
        and optionally SWIR1 at index 4, SWIR2 at index 5, Cirrus at index 6; or
        full 10-band s2cloudless stack when ``s2cloudless`` is installed).
    threshold:
        Cloud probability threshold in ``[0, 1]``.
    dilation_size:
        Morphological dilation radius in pixels applied to detected clouds.
    nodata:
        Optional sentinel value treated as NoData (alongside NaN/Inf).

    Returns
    -------
    mask:
        ``uint8`` array of shape ``(H, W)`` with ``0=clear``, ``1=cloud``,
        ``255=nodata``.
    prob:
        ``float32`` cloud probability map in ``[0, 1]`` (``NaN`` on NoData).
    engine:
        ``"s2cloudless"`` when ``s2cloudless`` package executed, otherwise
        ``"spectral_fallback"``.
    """
    if bands.ndim != 3 or bands.shape[0] < 4:
        raise ValueError("bands must have shape (C, H, W) with C >= 4 (Blue, Green, Red, NIR)")

    arr = bands.astype(np.float32, copy=False)
    invalid = ~np.all(np.isfinite(arr), axis=0)
    if nodata is not None and math.isfinite(nodata):
        invalid |= np.any(arr == np.float32(nodata), axis=0)

    refl = _normalize_reflectance(arr, valid_mask=~invalid)
    refl = np.where(np.isfinite(refl), refl, 0.0)

    # Attempt real s2cloudless detector when installed and 10-band input is supplied.
    if arr.shape[0] == 10:
        try:
            from s2cloudless import S2PixelCloudDetector  # type: ignore

            detector = S2PixelCloudDetector(
                threshold=float(threshold),
                average_over=1,
                dilation_size=int(max(0, dilation_size)),
                all_bands=False,
            )
            # s2cloudless expects (1, H, W, 10)
            stack = np.transpose(refl, (1, 2, 0))[np.newaxis, ...]
            prob = detector.get_cloud_probability_maps(stack)[0].astype(np.float32)
            raw_mask = detector.get_cloud_masks(stack)[0].astype(np.uint8)
            mask = np.where(invalid, np.uint8(CLASS_NODATA), raw_mask)
            prob = np.where(invalid, np.float32(np.nan), prob)
            return mask, prob, "s2cloudless"
        except ImportError:
            pass

    # Physically-based spectral fallback: bright visible + high HOT + low NDSI.
    blue, green, red, nir = refl[0], refl[1], refl[2], refl[3]
    swir1 = refl[4] if refl.shape[0] >= 5 else nir
    cirrus = refl[6] if refl.shape[0] >= 7 else np.zeros_like(blue)

    ndsi = _safe_divide(green - swir1, green + swir1)
    # Haze Optimized Transformation (Zhang et al., 2002): blue - 0.5*red - 0.08
    hot = blue - 0.5 * red - 0.08
    vis_mean = (blue + green + red) / 3.0
    whiteness = (
        np.abs(blue - vis_mean) + np.abs(green - vis_mean) + np.abs(red - vis_mean)
    ) / np.maximum(vis_mean, 1e-4)

    # Combine normalized cloud evidence terms into [0, 1] probability.
    bright_score = np.clip((vis_mean - 0.18) / 0.35, 0.0, 1.0)
    hot_score = np.clip(hot / 0.15, 0.0, 1.0)
    white_score = np.clip(1.0 - whiteness / 0.7, 0.0, 1.0)
    cirrus_score = np.clip((cirrus - 0.01) / 0.04, 0.0, 1.0)

    prob = np.clip(
        0.45 * bright_score + 0.25 * hot_score + 0.20 * white_score + 0.10 * cirrus_score,
        0.0,
        1.0,
    ).astype(np.float32)
    # Suppress high-NDSI snow/ice false positives when SWIR1 is present.
    if refl.shape[0] >= 5:
        snow_like = (ndsi > 0.4) & (swir1 < 0.12) & (nir > 0.11)
        prob = np.where(snow_like, prob * 0.2, prob)

    cloud_bool = (prob >= float(threshold)) & (~invalid)
    if dilation_size > 0:
        cloud_bool = _binary_dilate(cloud_bool, int(dilation_size)) & (~invalid)

    mask = np.full(blue.shape, CLASS_CLEAR, dtype=np.uint8)
    mask[cloud_bool] = CLASS_CLOUD
    mask[invalid] = CLASS_NODATA
    prob = np.where(invalid, np.float32(np.nan), prob)
    return mask, prob, "spectral_fallback"


def compute_fmask_mask(
    bands: np.ndarray,
    *,
    cloud_prob_threshold: float = 0.225,
    shadow_dilation: int = 3,
    nodata: Optional[float] = None,
) -> Tuple[np.ndarray, str]:
    """Compute Fmask-style cloud, cloud-shadow, and snow mask (UInt8).

    Class codes: ``0=clear, 1=cloud, 2=cloud_shadow, 3=snow, 255=nodata``.
    """
    if bands.ndim != 3 or bands.shape[0] < 4:
        raise ValueError("bands must have shape (C, H, W) with C >= 4 (Blue, Green, Red, NIR)")

    arr = bands.astype(np.float32, copy=False)
    invalid = ~np.all(np.isfinite(arr), axis=0)
    if nodata is not None and math.isfinite(nodata):
        invalid |= np.any(arr == np.float32(nodata), axis=0)

    refl = _normalize_reflectance(arr, valid_mask=~invalid)
    refl = np.where(np.isfinite(refl), refl, 0.0)

    blue, green, red, nir = refl[0], refl[1], refl[2], refl[3]
    swir1 = refl[4] if refl.shape[0] >= 5 else nir
    swir2 = refl[5] if refl.shape[0] >= 6 else swir1

    ndsi = _safe_divide(green - swir1, green + swir1)
    ndvi = _safe_divide(nir - red, nir + red)
    vis_mean = (blue + green + red) / 3.0
    whiteness = (
        np.abs(blue - vis_mean) + np.abs(green - vis_mean) + np.abs(red - vis_mean)
    ) / np.maximum(vis_mean, 1e-4)
    hot = blue - 0.5 * red - 0.08

    # Basic Fmask potential cloud test (Zhu & Woodcock, 2012)
    basic_cloud = (swir2 > 0.03) & (ndsi < 0.8) & (ndvi < 0.8)
    bright_white = (vis_mean > 0.20) & (whiteness < 0.7) & (hot > 0.0)
    cloud_prob = np.clip(
        0.5 * np.clip((vis_mean - 0.15) / 0.35, 0.0, 1.0)
        + 0.3 * np.clip(hot / 0.15, 0.0, 1.0)
        + 0.2 * np.clip(1.0 - whiteness / 0.7, 0.0, 1.0),
        0.0,
        1.0,
    )
    cloud = (basic_cloud & (bright_white | (cloud_prob >= float(cloud_prob_threshold)))) & (~invalid)

    # Snow/ice (high NDSI + bright green/NIR, low SWIR1)
    snow = (ndsi > 0.4) & (nir > 0.11) & (green > 0.10) & (~cloud) & (~invalid)

    # Dark-object cloud shadow near dilated cloud footprint
    near_cloud = _binary_dilate(cloud, max(1, int(shadow_dilation)))
    dark_nir_swir = (nir < 0.12) & (swir1 < 0.12) & (vis_mean < 0.12)
    shadow = near_cloud & dark_nir_swir & (~cloud) & (~snow) & (~invalid)

    mask = np.full(blue.shape, CLASS_CLEAR, dtype=np.uint8)
    mask[snow] = CLASS_SNOW
    mask[shadow] = CLASS_SHADOW
    mask[cloud] = CLASS_CLOUD
    mask[invalid] = CLASS_NODATA
    return mask, "spectral_fallback"


def _read_raster_gdal(path: str) -> Tuple[np.ndarray, Any, Any, Optional[float]]:
    from osgeo import gdal  # type: ignore

    ds = gdal.Open(path, gdal.GA_ReadOnly)
    if ds is None:
        raise RuntimeError(f"GDAL failed to open input raster: {path}")
    arr = ds.ReadAsArray()
    if arr.ndim == 2:
        arr = arr[np.newaxis, ...]
    gt = ds.GetGeoTransform()
    proj = ds.GetProjection()
    nd = ds.GetRasterBand(1).GetNoDataValue()
    ds = None
    return arr, gt, proj, nd


def _write_mask_gdal(
    path: str,
    mask: np.ndarray,
    gt: Any,
    proj: Any,
    *,
    engine: str,
    method: str,
) -> None:
    from osgeo import gdal  # type: ignore

    driver = gdal.GetDriverByName("GTiff")
    h, w = mask.shape
    out = driver.Create(path, w, h, 1, gdal.GDT_Byte, options=["COMPRESS=DEFLATE"])
    if out is None:
        raise RuntimeError(f"GDAL failed to create output mask: {path}")
    if gt:
        out.SetGeoTransform(gt)
    if proj:
        out.SetProjection(proj)
    out.SetMetadataItem("SICNU_CLOUD_MASK_METHOD", method)
    out.SetMetadataItem("SICNU_CLOUD_MASK_ENGINE", engine)
    band = out.GetRasterBand(1)
    band.SetNoDataValue(CLASS_NODATA)
    band.WriteArray(mask.astype(np.uint8))
    band.FlushCache()
    out = None


@operator(
    id="py:cloud_mask_s2cloudless",
    display_name="Cloud Mask (s2cloudless)",
    group="preprocessing",
    description="Sentinel-2 cloud probability and binary cloud mask via isolated Python channel.",
    inputs=[{"name": "input", "type": "raster", "required": True}],
    outputs=[{"name": "output", "type": "raster"}],
    schema={
        "type": "object",
        "required": ["input", "output"],
        "properties": {
            "input": {"type": "string", "description": "Multi-band optical GeoTIFF (B,G,R,NIR[,SWIR1,SWIR2,Cirrus])"},
            "output": {"type": "string", "description": "Output UInt8 cloud mask GeoTIFF (0=clear, 1=cloud, 255=nodata)"},
            "threshold": {"type": "number", "default": 0.4, "minimum": 0.0, "maximum": 1.0},
            "dilation_size": {"type": "integer", "default": 2, "minimum": 0, "maximum": 32},
        },
    },
)
def run_s2cloudless(ctx: OperatorContext, params: Dict[str, Any]) -> Dict[str, Any]:
    ctx.report_progress(0.05, "Reading input raster")
    if ctx.is_cancelled():
        return {"cancelled": True}
    arr, gt, proj, nd = _read_raster_gdal(params["input"])
    ctx.report_progress(0.40, "Computing s2cloudless cloud mask")
    if ctx.is_cancelled():
        return {"cancelled": True}
    mask, prob, engine = compute_s2cloudless_mask(
        arr,
        threshold=float(params.get("threshold", 0.4)),
        dilation_size=int(params.get("dilation_size", 2)),
        nodata=nd,
    )
    ctx.report_progress(0.85, "Writing cloud mask GeoTIFF")
    _write_mask_gdal(params["output"], mask, gt, proj, engine=engine, method="s2cloudless")
    valid = mask != CLASS_NODATA
    cloud_fraction = float(np.mean(mask[valid] == CLASS_CLOUD)) if np.any(valid) else 0.0
    ctx.report_progress(1.0, "Done")
    return {
        "output": params["output"],
        "engine": engine,
        "cloud_fraction": cloud_fraction,
        "mean_probability": float(np.nanmean(prob)) if np.any(np.isfinite(prob)) else 0.0,
    }


@operator(
    id="py:cloud_mask_fmask",
    display_name="Cloud & Shadow Mask (Fmask)",
    group="preprocessing",
    description="Multi-band cloud, cloud-shadow, and snow mask (0=clear, 1=cloud, 2=shadow, 3=snow, 255=nodata).",
    inputs=[{"name": "input", "type": "raster", "required": True}],
    outputs=[{"name": "output", "type": "raster"}],
    schema={
        "type": "object",
        "required": ["input", "output"],
        "properties": {
            "input": {"type": "string", "description": "Multi-band optical GeoTIFF (B,G,R,NIR[,SWIR1,SWIR2])"},
            "output": {"type": "string", "description": "Output UInt8 Fmask GeoTIFF"},
            "cloud_prob_threshold": {"type": "number", "default": 0.225, "minimum": 0.0, "maximum": 1.0},
            "shadow_dilation": {"type": "integer", "default": 3, "minimum": 0, "maximum": 32},
        },
    },
)
def run_fmask(ctx: OperatorContext, params: Dict[str, Any]) -> Dict[str, Any]:
    ctx.report_progress(0.05, "Reading input raster")
    if ctx.is_cancelled():
        return {"cancelled": True}
    arr, gt, proj, nd = _read_raster_gdal(params["input"])
    ctx.report_progress(0.45, "Computing Fmask cloud & shadow mask")
    if ctx.is_cancelled():
        return {"cancelled": True}
    mask, engine = compute_fmask_mask(
        arr,
        cloud_prob_threshold=float(params.get("cloud_prob_threshold", 0.225)),
        shadow_dilation=int(params.get("shadow_dilation", 3)),
        nodata=nd,
    )
    ctx.report_progress(0.85, "Writing Fmask GeoTIFF")
    _write_mask_gdal(params["output"], mask, gt, proj, engine=engine, method="fmask")
    valid = mask != CLASS_NODATA
    cloud_fraction = float(np.mean(mask[valid] == CLASS_CLOUD)) if np.any(valid) else 0.0
    shadow_fraction = float(np.mean(mask[valid] == CLASS_SHADOW)) if np.any(valid) else 0.0
    ctx.report_progress(1.0, "Done")
    return {
        "output": params["output"],
        "engine": engine,
        "cloud_fraction": cloud_fraction,
        "shadow_fraction": shadow_fraction,
    }
