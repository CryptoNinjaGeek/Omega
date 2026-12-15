# modelgen: low-poly textured models for the demos

Generates `.glb` models and their textures into `Demo/Resources/models`.
They use the same format as the Kenney props already there (glTF binary,
flat-shaded, origin at the base, +Y up, +Z forward, ~1 unit = 1 tile).
They load through `Loader::loadModel` / `loadModelPreTransformed` unchanged.

```bash
python3 tools/modelgen/generate.py            # rebuild all textures + models
python3 tools/modelgen/generate.py tree-oak   # rebuild selected models
python3 tools/modelgen/generate.py --preview  # also render previews/models.png
python3 tools/modelgen/preview.py out.png Demo/Resources/models/tree.glb   # preview any .glb
```

Pure Python 3 standard library: no Blender, no pip packages.

## Files

| File | What it does |
|------|--------------|
| `textures.py` | Procedural 256×256 textures (bark, birch bark, leaves ×3, pine needles, stone, wood end-grain, planks, snow, mushroom cap/stem, wool, dark fur). All tile seamlessly except `wood-end`, which is mapped radially. |
| `lowpoly.py` | Modelling kit: lathe (`rings`), jittered icosphere (`blob`), `box`; UV mapping; multi-material GLB writer. |
| `models.py` | The model definitions plus the `MODELS` table (name → builder, output path). |
| `preview.py` | Software renderer that reads a `.glb` from disk and shades it like `prop.fs`. |

## Surfaces: textures vs palette

Every surface name passed to a primitive is either:

* **Textured** (a key of `TEXTURED_PROPS` / `TEXTURED_ANIMALS` in `lowpoly.py`).
  The surface gets its own glTF material and tiling texture under
  `Textures/nature/` (props) or `animals/Textures/` (animals), and real UVs:
  * Lathed parts (trunks, stems, cones) get cylindrical UVs that wrap a whole
    number of times, so there is no seam.
  * Cut ends get radial UVs.
  * Blobs and boxes get planar UVs per face.

  `density` sets the texture repeats per world unit.
* **A palette colour** (a key of `PROPS_PALETTE` / `ANIMALS_PALETTE`). This
  samples the shared Kenney `colormap.png`, the way the existing models do,
  with a light-to-dark gradient by height. Use it for tiny details like
  petals, berries and eyes.

A model may mix both: each material becomes one primitive, and the engine
turns each primitive into one mesh.

## Adding a model

1. Write a builder in `models.py` that returns a `Node`. A prop is one `Node`
   with a `Mesh`. An animal is `name -> root -> body/leg-*`, with each part's
   pivot in its `translation`; copy `animal_sheep`.
2. Register it in `MODELS`, then run `generate.py --preview` and check the sheet.
3. To add a texture, write a generator in `textures.py`, list it in
   `TEXTURES`, then map a surface name to it in `lowpoly.TEXTURED_*`.
