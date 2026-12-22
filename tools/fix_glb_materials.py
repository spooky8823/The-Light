#!/usr/bin/env python3
"""Rewrites GLB materials that use KHR_materials_pbrSpecularGlossiness (raylib can't read them, so the model shows up
white) into ordinary metallic-roughness materials, keeping the diffuse texture as the base colour.

    python3 tools/fix_glb_materials.py assets/models/american_house.glb [more.glb ...]

The file is rewritten in place. Only the JSON part of the GLB changes; the binary (meshes, textures) is untouched.
"""
import json, struct, sys

def fix(path):
    d = open(path, 'rb').read()
    magic, ver, length = struct.unpack_from('<4sII', d, 0)
    off, chunks = 12, []
    while off < length:
        cl, ct = struct.unpack_from('<II', d, off)
        chunks.append((ct, d[off + 8: off + 8 + cl]))
        off += 8 + cl
    js = json.loads(chunks[0][1])
    changed = 0
    for m in js.get('materials', []):
        ext = m.get('extensions', {}).get('KHR_materials_pbrSpecularGlossiness')
        if ext is None:
            continue
        pbr = {'baseColorFactor': ext.get('diffuseFactor', [1, 1, 1, 1]), 'metallicFactor': 0.0,
               'roughnessFactor': 1.0 - 0.5 * ext.get('glossinessFactor', 0.5)}
        if 'diffuseTexture' in ext:
            pbr['baseColorTexture'] = ext['diffuseTexture']
        m['pbrMetallicRoughness'] = pbr
        del m['extensions']['KHR_materials_pbrSpecularGlossiness']
        if not m['extensions']:
            del m['extensions']
        changed += 1
    for key in ('extensionsUsed', 'extensionsRequired'):
        if key in js:
            js[key] = [e for e in js[key] if e != 'KHR_materials_pbrSpecularGlossiness']
            if not js[key]:
                del js[key]
    if not changed:
        print(path, ': nothing to fix')
        return
    blob = json.dumps(js, separators=(',', ':')).encode()
    blob += b' ' * (-len(blob) % 4)
    out = b''
    for i, (ct, data) in enumerate(chunks):
        if i == 0:
            data = blob
        out += struct.pack('<II', len(data), ct) + data
    out = struct.pack('<4sII', magic, ver, 12 + len(out)) + out
    open(path, 'wb').write(out)
    print(path, ': converted', changed, 'materials')

for p in sys.argv[1:]:
    fix(p)