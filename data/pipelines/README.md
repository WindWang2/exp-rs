# Teaching / Agent Pipeline Examples

JSON pipelines for `sicnu_geo_rs_cli --pipeline <file.json>` and the MCP
`run_workflow` tool.

Schema: see `data/schemas/pipeline_schema.json`.

Every STEP carries a string `id` (e.g. `"id": "ndvi"`): the workflow
validator is fail-closed about it — dependencies reference step ids and
checkpoint restore refuses duplicate blank ids (`workflowDefinitionFromJson`,
"step: missing 'id'"). The CLI `--pipeline` lane accepts the same documents.

`ndvi_smooth.json` is the documented `run_workflow` sample (ADR 0227) and
is written to run unchanged on both lanes: its paths are relative to the
working directory (`SICNU_MCP_WORKSPACE` on the MCP surface), and its second
step reads the first step's product through the `$ndvi.output` placeholder —
the engine derives the step dependency from the reference and substitutes
the produced path at dispatch. Place a 4-band `input.tif` beside it (or edit
that one path) and run it.

## Usage

```bash
# List operators
./cmake-build/sicnu_geo_rs_cli --list

# Print operator schema
./cmake-build/sicnu_geo_rs_cli --schema rs:spectral_index

# Run a pipeline (headless)
./cmake-build/sicnu_geo_rs_cli --pipeline data/pipelines/ndvi_smooth.json
```

## Files

| File | Purpose |
|------|---------|
| `ndvi_smooth.json` | Spectral index (NDVI) then OpenCV Gaussian blur |
| `reproject_clip.json` | Reproject to Web Mercator then clip by extent |
| `supervised_classify.json` | SVM land-cover from `training_samples.shp` |
| `train_then_predict.json` | Train + save model, then predict-only with `modelIn` |
| `obia_segment.json` | Simple OBIA object segmentation |
| `obia_classify.json` | Full OBIA classify (objects + ROI train + SVM) |
| `obia_export.json` | Segment → stats CSV → polygon shapefile |
| `obia_hierarchy.json` | Hierarchical OBIA V1 (OTB MeanShift+Watershed+link+optional classify) |

Edit `input` / `output` paths to match your local data. Sample GeoTIFFs live under `data/samples/`.

### Classification / OBIA notes

- `rs:kmeans_classification` — unsupervised (no samples)
- `rs:supervised_classification` — train from polygons (`classField`) **or** predict-only with `modelIn`
- `rs:obia_segment` — teaching object segmentation (smooth → quantize → CC)
- `rs:obia_classify` — segment + mean features + ROI majority label + classify objects
- `rs:obia_hierarchy` — hierarchical OBIA V1 via analysis library (requires OTB; optional training→class raster)
- `rs:segment_stats` — per-object mean/area table (CSV)
- `gdal:polygonize` — label/class raster → polygons
