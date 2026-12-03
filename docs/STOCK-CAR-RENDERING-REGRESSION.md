# Stock car geometry and livery regression checks

Covered decals previously moved individual polygon corners by up to about 2 cm.
Adjacent panels kept their original corners, opening visible cracks in the Demio
GL-X and Impreza 22B, among other models. Removing every livery correction also
hides the Audi TT LM nose flag and Lancia Delta S4 windshield banners.

The body now keeps its vertex positions. Covered livery requests a bounded depth
priority in the mono and stereo vertex shaders. Body and reflection passes use
the same priority. The former 1 mm per-polygon surface displacement is also
removed; coplanar decals use depth priority without separating shared edges. Glass and headlight housings remain occluders. This is a
targeted correction, not a replacement for the original ordering table.

## Required checks

Build with `BUILD_TESTING=ON` and a Vulkan SDK:

```text
cmake --build <build> --target gt2assetchecks gt2stockcarcoverage gt2stockliveryaudit gt2stocksurfaceaudit
<build>/gt2assetchecks
<build>/gt2stockcarcoverage <simulation-disc-directory> <coverage-output>
<build>/gt2stockliveryaudit <simulation-disc-directory> <livery-output>
<build>/gt2stocksurfaceaudit <simulation-disc-directory> <surface-output>
```

All three visual tests run offscreen without opening a game window. They require a
locally imported Simulation disc; game assets are not included in the tests.
Run all three together with CTest:

```text
cmake -S . -B <build> -DBUILD_TESTING=ON -DGT2_ASSET_TEST_DISC=<simulation-disc-directory>
ctest --test-dir <build> -L stock-car --output-on-failure
```

CTest returns failure if any of the three checks fails.

* **Coverage:** scans every day model in the supplied volume at eight angles.
  It renders a green body over a magenta background, compares interior coverage
  with the same mesh without decal priority, and independently requires vertex
  positions to remain identical. Existing silhouette edges are excluded from
  pixel comparison. `coverage.csv` records every model and angle; failed views
  retain the reference and actual PNGs. Optional car IDs select a focused run
  and retain all its captures, for example `a2gln s222r`.
  Flat helper/logo models can have zero reference pixels edge-on; every model
  must still have measurable reference coverage in at least one view.
* **Livery:** renders the Audi TT LM nose flag and Lancia Delta S4 windshield
  banners red against the green body. It compares their visible coverage with
  an unobstructed reference at three angles and two distances, in mono and
  stereo. `livery.csv` and PNGs retain the measurements. Disabling decal priority
  with `GT2_AUDIT_DISABLE_DECAL_PRIORITY=1` is a negative control and must fail.
* **Surface pinholes:** reconstructs the reference directly from the model file,
  independently of `BuildCarMesh`, and compares it against the rendered mesh at
  eight angles. Any changed shell vertex or even one new interior background
  pixel fails. The reference has no depth priority; intentional lamp-lens
  corrections are excluded from both images. This catches the former 1 mm
  per-polygon displacement, which opened tiny holes despite unchanged textures.
  Both catalogue tests accept `GT2_AUDIT_SIZE=1536` for close inspection (default
  512; supported range 256-2048).
* **Unit checks:** cover authored layer priority, unchanged mesh coordinates,
  shared body edges, coplanar decal priority, and rejection of an unrelated crossing glass plane.

For parallel catalogue runs, set `GT2_AUDIT_SHARDS=N` and
`GT2_AUDIT_SHARD=0..N-1`, using a separate output directory per process. Merge
the CSVs and verify unique model/angle coverage before reporting success.

These tests check geometry and livery visibility. They do not establish headset
FPS or replace inspection of the textured body and its reflection pass.
