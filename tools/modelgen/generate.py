#!/usr/bin/env python3
"""Build the generated textures and .glb models into Demo/Resources/models.

    python3 tools/modelgen/generate.py            # everything
    python3 tools/modelgen/generate.py tree-oak   # just some models
    python3 tools/modelgen/generate.py --preview  # also write previews/*.png

Pure standard-library Python 3; no Blender or pip packages needed.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import pngio  # noqa: E402
from lowpoly import write_glb  # noqa: E402
from models import MODELS  # noqa: E402
from textures import SIZE, TEXTURES  # noqa: E402

OUT = os.path.normpath(os.path.join(HERE, '..', '..', 'Demo', 'Resources', 'models'))


def main(argv):
    preview = '--preview' in argv
    names = [a for a in argv if not a.startswith('--')] or list(MODELS)
    unknown = [n for n in names if n not in MODELS]
    if unknown:
        sys.exit(f'unknown model(s): {", ".join(unknown)}; known: {", ".join(MODELS)}')

    for rel, make in TEXTURES.items():
        path = os.path.join(OUT, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        pngio.write_png(path, SIZE, SIZE, make())
        print('texture', rel)

    built = []
    for name in names:
        build, rel = MODELS[name]
        path = os.path.join(OUT, rel)
        root = build()
        write_glb(path, root)
        built.append((name, path))
        print('model  ', rel, f'({os.path.getsize(path) // 1024} KB)')

    if preview:
        from preview import render_sheet
        out = os.path.join(HERE, 'previews', 'models.png')
        os.makedirs(os.path.dirname(out), exist_ok=True)
        render_sheet([p for _, p in built], out)
        print('preview', os.path.relpath(out))


if __name__ == '__main__':
    main(sys.argv[1:])
