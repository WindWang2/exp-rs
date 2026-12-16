#!/usr/bin/env python3
# scripts/gen_lab_fixtures.py — D3 lab track local verification fixtures.
#
# Generates deterministic synthetic rasters under data/labs/_tmp/ (gitignored,
# deleted before the PR — never commit generated rasters). The committed
# products of this track remain the *data requirement specs* in
# data/labs/data-specs/, consumed by D1; this script only exists so the four
# lab pipelines can be executed headlessly for local evidence.
#
# Resource caps honored (track Autonomy default 5): temporal stacks are
# ≤12 epochs, ≤512×512, float32 with 8-bit (1/255) value quantization.
#
# Usage: python3 scripts/gen_lab_fixtures.py <lab> --out <dir> [--seed 42]
#   lab: temporal | sar | hyperspectral | landcover

import argparse
import math
import os
import sys

import numpy as np

try:
    from osgeo import gdal, osr
except ImportError:  # pragma: no cover
    sys.exit("GDAL Python bindings required: python3 -c 'from osgeo import gdal'")

gdal.UseExceptions()

WIDTH, HEIGHT = 256, 256
ORIGIN_X, ORIGIN_Y = 102.5, 30.5
PIXEL = 0.001

TEMPORAL_DATES = [
    "2024-01-15", "2024-02-15", "2024-03-15", "2024-04-15",
    "2024-05-15", "2024-06-15", "2024-07-15", "2024-08-15",
    "2024-09-15", "2024-10-15", "2024-11-15", "2024-12-15",
]


def day_of_year(date_str):
    from datetime import date
    y, m, d = (int(p) for p in date_str.split("-"))
    return date(y, m, d).timetuple().tm_yday


class Rng:
    """Deterministic uniform/normal RNG (xorshift, no external deps)."""

    def __init__(self, seed):
        self.state = seed & 0xFFFFFFFF or 0x9E3779B9

    def next_u32(self):
        x = self.state
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        self.state = x
        return x

    def uniform(self):
        return self.next_u32() / 4294967296.0

    def normal(self):
        # Box-Muller
        u1 = max(self.uniform(), 1e-12)
        u2 = self.uniform()
        return math.sqrt(-2.0 * math.log(u1)) * math.cos(2.0 * math.pi * u2)


def quantize8(v):
    """8-bit-scaled float32: reflectance quantized to 1/255 steps."""
    return round(max(0.0, min(1.0, v)) * 255.0) / 255.0


def quantize8_positive(v):
    """Hyperspectral reflectance quantization with the SID positive floor."""
    return max(1.0 / 255.0, quantize8(v))


def write_gtiff(path, bands_data, dates=None, band_roles=None, dtype=gdal.GDT_Float32,
                grid=None):
    drv = gdal.GetDriverByName("GTiff")
    nb = len(bands_data)
    ds = drv.Create(path, WIDTH, HEIGHT, nb, dtype,
                    options=["COMPRESS=DEFLATE", "TILED=NO"])
    if grid is None:
        ds.SetGeoTransform((ORIGIN_X, PIXEL, 0.0, ORIGIN_Y, 0.0, -PIXEL))
        srs = osr.SpatialReference()
        srs.ImportFromEPSG(4326)
        ds.SetProjection(srs.ExportToWkt())
    else:
        grid(ds)
    if dates:
        ds.SetMetadataItem("SICNU_ACQUISITION_DATE", dates)
    np_dtype = np.float32 if dtype == gdal.GDT_Float32 else np.uint8
    for i, plane in enumerate(bands_data, start=1):
        band = ds.GetRasterBand(i)
        band.WriteArray(np.asarray(plane, dtype=np_dtype))
        if band_roles and i in band_roles:
            band.SetMetadataItem("SICNU_BAND_ROLE", band_roles[i])
    ds.FlushCache()
    ds = None


def make_zone_masks():
    """Class-code plane: 1 forest, 2 cropland, 3 water, 4 disturbance.
    No separate bare-soil class: every pixel belongs to one of the four."""
    codes = [[3] * WIDTH for _ in range(HEIGHT)]
    for y in range(HEIGHT):
        for x in range(WIDTH):
            if x >= 25:
                codes[y][x] = 1 if y < 100 else 2
    for y in range(130, 194):
        for x in range(60, 108):
            codes[y][x] = 4                # disturbance patch inside cropland
    return codes


def cropland_ndvi(doy):
    """Unimodal seasonal curve: base 0.15, peak 0.80 at DOY 200 (sigma 75 d)."""
    return 0.15 + 0.65 * math.exp(-0.5 * ((doy - 200) / 75.0) ** 2)


def gen_sar(out_dir, seed):
    """Single-pol (VV) before/after pair + DEM + NoData demo stack.

    DN convention: sigma0_true = (DN / CAL_A)^2 with CAL_A = 100, so the lab's
    rs:sar_calibrate step (calibrationA=100) inverts the sensor DN scaling.
    Speckle: 4-look intensity speckle, X ~ Erlang(L=4)/4 (unit mean).
    """
    rng = Rng(seed)
    cal_a = 100.0
    looks = 4

    def sigma0_field(with_change):
        codes = make_zone_masks()
        field = [[0.0] * WIDTH for _ in range(HEIGHT)]
        for y in range(HEIGHT):
            for x in range(WIDTH):
                c = codes[y][x]
                if c == 3:        # water: smooth, dark
                    s0 = 0.0063   # -22 dB
                elif c == 1:      # forest: volume scattering
                    s0 = 0.0251   # -16 dB
                else:             # cropland (code 2)
                    s0 = 0.0631   # -12 dB
                if with_change and c == 1 and 20 <= x < 60 and 20 <= y < 60:
                    s0 = 0.1585   # -8 dB clear-cut debris (bright change patch)
                field[y][x] = s0
        return field

    # Projected grid (UTM 48N, 10 m pixels): rs:sar_terrain_correction
    # rejects geographic DEMs (Horn denominators in degrees are meaningless).
    SAR_ORIGIN_X, SAR_ORIGIN_Y, SAR_PIXEL = 500000.0, 3300000.0, 10.0

    def sar_grid(ds):
        ds.SetGeoTransform((SAR_ORIGIN_X, SAR_PIXEL, 0.0, SAR_ORIGIN_Y, 0.0, -SAR_PIXEL))
        srs = osr.SpatialReference()
        srs.ImportFromEPSG(32648)
        ds.SetProjection(srs.ExportToWkt())

    def render(path, s0_field):
        band = [[0.0] * WIDTH for _ in range(HEIGHT)]
        for y in range(HEIGHT):
            for x in range(WIDTH):
                # 4-look intensity speckle: X ~ Erlang(L=4)/4, unit mean —
                # -ln(U1·U2·U3·U4)/L.
                u = 1.0
                for _ in range(looks):
                    u *= max(rng.uniform(), 1e-12)
                speckle = -math.log(u) / looks
                dn = cal_a * math.sqrt(s0_field[y][x] * speckle)
                band[y][x] = round(dn)  # 16-bit-like DN quantization
        drv = gdal.GetDriverByName("GTiff")
        ds = drv.Create(path, WIDTH, HEIGHT, 1, gdal.GDT_Float32)
        sar_grid(ds)
        ds.SetMetadataItem("SICNU_MODALITY", "sar")
        ds.SetMetadataItem("SICNU_POLARIZATIONS", "VV")
        b = ds.GetRasterBand(1)
        b.WriteArray(np.asarray(band, dtype=np.float32))
        b.SetMetadataItem("SICNU_BAND_ROLE", "vv")
        ds.FlushCache()
        ds = None
        print(f"wrote {path}")

    d = os.path.join(out_dir, "sar")
    os.makedirs(d, exist_ok=True)
    render(os.path.join(d, "sar_before_dn.tif"), sigma0_field(with_change=False))
    render(os.path.join(d, "sar_after_dn.tif"), sigma0_field(with_change=True))

    # Grading-aux: change ground truth (byte mask, 1 = planted change patch).
    codes = make_zone_masks()
    change_gt = [[1.0 if codes[y][x] == 1 and 20 <= x < 60 and 20 <= y < 60 else 0.0
                  for x in range(WIDTH)] for y in range(HEIGHT)]
    p = os.path.join(d, "change_groundtruth.tif")
    write_gtiff(p, [change_gt], dtype=gdal.GDT_Byte,
                grid=sar_grid)
    print(f"wrote {p}")

    # DEM for the #785 terrain-correction demo: gentle hills 100–800 m.
    dem = [[100.0 + 350.0 * (1.0 + math.sin(2 * math.pi * x / 180.0)
                             * math.cos(2 * math.pi * y / 220.0))
            for x in range(WIDTH)] for y in range(HEIGHT)]
    p = os.path.join(d, "dem.tif")
    drv = gdal.GetDriverByName("GTiff")
    ds = drv.Create(p, WIDTH, HEIGHT, 1, gdal.GDT_Float32)
    sar_grid(ds)
    ds.GetRasterBand(1).WriteArray(np.asarray(dem, dtype=np.float32))
    ds.FlushCache()
    ds = None
    print(f"wrote {p}")

    # #803 demo stack: band1 = before DN, band2 = after DN with a NoData hole
    # (value 0, declared sentinel) in the top-left corner of band 2 only.
    p = os.path.join(d, "sar_stack_dn.tif")
    drv = gdal.GetDriverByName("GTiff")
    ds = drv.Create(p, WIDTH, HEIGHT, 2, gdal.GDT_Float32)
    sar_grid(ds)
    ds.SetMetadataItem("SICNU_MODALITY", "sar")
    ds.SetMetadataItem("SICNU_POLARIZATIONS", "VV")
    b1 = [[0.0] * WIDTH for _ in range(HEIGHT)]
    b2 = [[0.0] * WIDTH for _ in range(HEIGHT)]
    for src, dst in ((os.path.join(d, "sar_before_dn.tif"), b1),
                     (os.path.join(d, "sar_after_dn.tif"), b2)):
        s = gdal.Open(src)
        arr = s.GetRasterBand(1).ReadAsArray()
        for y in range(HEIGHT):
            for x in range(WIDTH):
                dst[y][x] = arr[y][x]
        s = None
    for y in range(0, 20):
        for x in range(0, 20):
            b2[y][x] = 0.0
    ds.GetRasterBand(1).WriteArray(np.asarray(b1, dtype=np.float32))
    ds.GetRasterBand(2).WriteArray(np.asarray(b2, dtype=np.float32))
    ds.GetRasterBand(2).SetNoDataValue(0.0)
    ds.FlushCache()
    ds = None
    print(f"wrote {p}")


HSI_WIDTH, HSI_HEIGHT = 256, 256

# Zone layout from data/labs/data-specs/lab10_hyperspectral_analysis.json:
# [0,86) water | [86,94) water->vegetation mix | [94,171) vegetation |
# [171,179) vegetation->soil mix | [179,256) bare soil.
def hsi_zone_abundances(x):
    """Return (water_f, veg_f, soil_f, zone_code) for column x."""
    if x < 86:
        return 1.0, 0.0, 0.0, 1
    if x < 94:
        a = (x - 86) / 8.0          # water -> vegetation ramp
        return 1.0 - a, a, 0.0, 4
    if x < 171:
        return 0.0, 1.0, 0.0, 2
    if x < 179:
        a = (x - 171) / 8.0         # vegetation -> soil ramp
        return 0.0, 1.0 - a, a, 4
    return 0.0, 0.0, 1.0, 3


def gen_hyperspectral(out_dir, library_path, seed):
    """10-band VNIR scene built from the committed spectral library (single
    source of truth): pure blocks + linear transition mixtures + noise,
    quantized to 1/255 reflectance steps."""
    import json as _json
    with open(library_path, "r", encoding="utf-8") as fh:
        lib = _json.load(fh)
    spectra = {e["material"]: e["spectrum"] for e in lib["entries"]}
    wavelengths = lib["wavelengths"]
    nb = lib["bandCount"]
    rng = Rng(seed)
    d = os.path.join(out_dir, "hyperspectral")
    os.makedirs(d, exist_ok=True)

    planes = [[[0.0] * HSI_WIDTH for _ in range(HSI_HEIGHT)] for _ in range(nb)]
    zones = [[0] * HSI_WIDTH for _ in range(HSI_HEIGHT)]
    for y in range(HSI_HEIGHT):
        for x in range(HSI_WIDTH):
            fw, fv, fs, code = hsi_zone_abundances(x)
            zones[y][x] = code
            for b in range(nb):
                v = (fw * spectra["water"][b]
                     + fv * spectra["vegetation"][b]
                     + fs * spectra["bare_soil"][b])
                v = quantize8_positive(v + rng.normal() * 0.004)
                planes[b][y][x] = v

    p = os.path.join(d, "hsi_scene.tif")
    drv = gdal.GetDriverByName("GTiff")
    ds = drv.Create(p, HSI_WIDTH, HSI_HEIGHT, nb, gdal.GDT_Float32,
                    options=["COMPRESS=DEFLATE"])
    ds.SetGeoTransform((ORIGIN_X, PIXEL, 0.0, ORIGIN_Y, 0.0, -PIXEL))
    srs = osr.SpatialReference()
    srs.ImportFromEPSG(4326)
    ds.SetProjection(srs.ExportToWkt())
    ds.SetMetadataItem("SICNU_MODALITY", "hyperspectral")
    for b in range(nb):
        band = ds.GetRasterBand(b + 1)
        band.WriteArray(np.asarray(planes[b], dtype=np.float32))
        band.SetMetadataItem("WAVELENGTH", f"{wavelengths[b]:.1f}")
        band.SetMetadataItem("WAVELENGTH_UNIT", "nm")
    ds.FlushCache()
    ds = None
    print(f"wrote {p}")

    p = os.path.join(d, "hsi_zones.tif")
    write_gtiff_size(p, zones, HSI_WIDTH, HSI_HEIGHT)
    print(f"wrote {p}")


def write_gtiff_size(path, plane, width, height):
    """Single-band byte raster helper for grading-aux products."""
    drv = gdal.GetDriverByName("GTiff")
    ds = drv.Create(path, width, height, 1, gdal.GDT_Byte)
    ds.SetGeoTransform((ORIGIN_X, PIXEL, 0.0, ORIGIN_Y, 0.0, -PIXEL))
    srs = osr.SpatialReference()
    srs.ImportFromEPSG(4326)
    ds.SetProjection(srs.ExportToWkt())
    ds.GetRasterBand(1).WriteArray(np.asarray(plane, dtype=np.uint8))
    ds.FlushCache()
    ds = None


def gen_temporal(out_dir, seed):
    rng = Rng(seed)
    os.makedirs(out_dir, exist_ok=True)
    scenes_dir = os.path.join(out_dir, "temporal")
    os.makedirs(scenes_dir, exist_ok=True)
    codes = make_zone_masks()

    for date_str in TEMPORAL_DATES:
        doy = day_of_year(date_str)
        blue = [[0.0] * WIDTH for _ in range(HEIGHT)]
        green = [[0.0] * WIDTH for _ in range(HEIGHT)]
        red = [[0.0] * WIDTH for _ in range(HEIGHT)]
        nir = [[0.0] * WIDTH for _ in range(HEIGHT)]
        for y in range(HEIGHT):
            for x in range(WIDTH):
                c = codes[y][x]
                if c == 1:      # evergreen forest
                    ndvi = 0.75 + rng.normal() * 0.02
                    nir_p = 0.45
                elif c == 3:    # water
                    ndvi = -0.10 + rng.normal() * 0.02
                    nir_p = 0.03
                elif c == 4:    # disturbance patch: cropland curve, cut after Aug
                    if date_str <= "2024-08-15":
                        ndvi = cropland_ndvi(doy) + rng.normal() * 0.025
                    else:
                        ndvi = 0.12 + rng.normal() * 0.02
                    nir_p = 0.42
                else:           # cropland (code 2)
                    ndvi = cropland_ndvi(doy) + rng.normal() * 0.025
                    nir_p = 0.42
                n = quantize8(nir_p + rng.normal() * 0.01)
                r = quantize8(n * (1.0 - ndvi) / (1.0 + ndvi))
                g = quantize8((n + r) / 2.0)
                b = quantize8(r * 0.9)
                blue[y][x], green[y][x], red[y][x], nir[y][x] = b, g, r, n
        path = os.path.join(scenes_dir, f"scene_{date_str}.tif")
        write_gtiff(path, [blue, green, red, nir], dates=date_str,
                    band_roles={3: "red", 4: "nir"})
        print(f"wrote {path}")

    # Grading-aux product: class-code raster (byte). Declared in the lab's
    # data spec so D1 regenerates it for the real classroom environment.
    zones_path = os.path.join(scenes_dir, "zones.tif")
    zones_plane = [[float(codes[y][x]) for x in range(WIDTH)]
                   for y in range(HEIGHT)]
    write_gtiff(zones_path, [zones_plane], dtype=gdal.GDT_Byte)
    print(f"wrote {zones_path}")


# -------------------------------------------------------------- landcover
# RS16 accuracy-assessment chain: 32x32 Byte class maps with the SAME
# closed-form scene algebra as the committed grading fixtures
# (tests/fixtures/lab/generate_fixtures.py::gen_landcover):
#   classes 1..4 by row bands (rows 0-7 / 8-23 / 24-27 / 28-31),
#   truth-NoData block rows 16-17 x cols 0-15 (32 px),
#   EPSG:4326, 0.001 deg pixels, origin (100, 40), nodata 0.
# The classified stand-in merges the class-3 rows into class 2 — the classic
# "spectrally similar class absorbed" confusion — giving the closed form
# OA = 864/992 ≈ 0.871 documented in accuracy_agreement.rules.json.

LC_WIDTH = LC_HEIGHT = 32
LC_GT = (100.0, 0.001, 0.0, 40.0, 0.0, -0.001)


def _lc_class(r, _c):
    if r <= 7:
        return 1
    if r <= 23:
        return 2
    if r <= 27:
        return 3
    return 4


def _lc_invalid(r, c):
    return 16 <= r <= 17 and 0 <= c <= 15


def gen_landcover(out_dir, seed):
    del seed  # pure scene algebra — deterministic, no RNG involved

    truth = np.zeros((LC_HEIGHT, LC_WIDTH), dtype=np.uint8)
    classified = np.zeros((LC_HEIGHT, LC_WIDTH), dtype=np.uint8)
    for r in range(LC_HEIGHT):
        for c in range(LC_WIDTH):
            if _lc_invalid(r, c):
                continue
            truth[r, c] = _lc_class(r, c)
            classified[r, c] = 2 if _lc_class(r, c) == 3 else _lc_class(r, c)

    d = os.path.join(out_dir, "landcover")
    os.makedirs(d, exist_ok=True)
    drv = gdal.GetDriverByName("GTiff")
    for name, plane in (("landcover_truth.tif", truth),
                        ("landcover_classified.tif", classified)):
        path = os.path.join(d, name)
        ds = drv.Create(path, LC_WIDTH, LC_HEIGHT, 1, gdal.GDT_Byte,
                        options=["COMPRESS=DEFLATE", "TILED=NO"])
        ds.SetGeoTransform(LC_GT)
        srs = osr.SpatialReference()
        srs.ImportFromEPSG(4326)
        ds.SetProjection(srs.ExportToWkt())
        band = ds.GetRasterBand(1)
        band.SetNoDataValue(0)
        band.WriteArray(plane)
        ds.SetMetadataItem("SICNU_MODALITY", "optical")
        ds.FlushCache()
        ds = None
        print(f"wrote {path}")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("lab", choices=["temporal", "sar", "hyperspectral", "landcover"])
    ap.add_argument("--out", required=True, help="output dir (must end in data/labs/_tmp)")
    ap.add_argument("--seed", type=int, default=42)
    args = ap.parse_args()

    norm = os.path.normpath(args.out)
    if os.path.basename(norm) != "_tmp":
        sys.exit("refusing: --out must point at data/labs/_tmp (fixtures are never committed)")

    if args.lab == "temporal":
        gen_temporal(norm, args.seed)
    elif args.lab == "sar":
        gen_sar(norm, args.seed)
    elif args.lab == "hyperspectral":
        repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        lib = os.path.join(repo, "data", "labs", "spectral-library",
                           "lab10_sicnu_library.json")
        gen_hyperspectral(norm, lib, args.seed)
    elif args.lab == "landcover":
        gen_landcover(norm, args.seed)
    else:
        sys.exit(f"lab '{args.lab}' generator lands with its authoring phase")


if __name__ == "__main__":
    main()
