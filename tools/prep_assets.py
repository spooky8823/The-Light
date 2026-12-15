#!/usr/bin/env python3
"""Bakes assets/models/*.glb into small game-ready files in assets/veg/. Re-run after changing a model.
   pip install numpy pillow

File layout (.veg): "VEG1", f32 height, f32 radius, 3 x u8 far colour + pad, u32 parts,
then per part: char[32] texture, u32 vertexCount, vertices (f32 pos[3], f32 uv[2], u8 rgba[4])."""
import io, json, os, struct
import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets')
SRC, OUT = os.path.join(ROOT, 'models'), os.path.join(ROOT, 'veg')
SUN = np.array([.4, .8, .3]) / np.linalg.norm([.4, .8, .3])
rng = np.random.default_rng(7)

class Glb:
    def __init__(self, name):
        d = open(os.path.join(SRC, name + '.glb'), 'rb').read()
        n = struct.unpack('<I', d[12:16])[0]
        self.j, self.b = json.loads(d[20:20 + n]), d[28 + n:]
        self.parent = {c: i for i, node in enumerate(self.j['nodes']) for c in node.get('children', [])}

    def accessor(self, i):
        a = self.j['accessors'][i]; v = self.j['bufferViews'][a['bufferView']]
        dt = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}[a['componentType']]
        nc = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
        off = v.get('byteOffset', 0) + a.get('byteOffset', 0)
        size = dt().itemsize * nc
        stride = v.get('byteStride', size)
        raw = np.frombuffer(self.b, np.uint8, stride * (a['count'] - 1) + size, off)
        idx = np.arange(a['count'])[:, None] * stride + np.arange(size)[None, :]
        return np.frombuffer(raw[idx].tobytes(), dt).reshape(a['count'], nc)

    def local(self, n):
        if 'matrix' in n: return np.array(n['matrix']).reshape(4, 4).T
        x, y, z, w = n.get('rotation', [0, 0, 0, 1])
        r = np.array([[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w)],
                      [2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w)],
                      [2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y)]])
        m = np.eye(4); m[:3, :3] = r * np.array(n.get('scale', [1, 1, 1])); m[:3, 3] = n.get('translation', [0, 0, 0])
        return m

    def world(self, i):
        m = self.local(self.j['nodes'][i])
        while i in self.parent:
            i = self.parent[i]; m = self.local(self.j['nodes'][i]) @ m
        return m

    def chain(self, i):
        out = [self.j['nodes'][i].get('name', '')]
        while i in self.parent:
            i = self.parent[i]; out.append(self.j['nodes'][i].get('name', ''))
        return out

    def triangles(self):
        """Yields (node names up the tree, material index, pos[t,3,3], uv[t,3,2], normal[t,3,3])."""
        for i, node in enumerate(self.j['nodes']):
            if 'mesh' not in node: continue
            m = self.world(i); nm = np.linalg.inv(m[:3, :3]).T
            for p in self.j['meshes'][node['mesh']]['primitives']:
                pos = self.accessor(p['attributes']['POSITION']) @ m[:3, :3].T + m[:3, 3]
                nor = self.accessor(p['attributes']['NORMAL']) @ nm.T
                nor /= np.maximum(np.linalg.norm(nor, axis=1, keepdims=True), 1e-9)
                uv = self.accessor(p['attributes']['TEXCOORD_0']).astype(np.float32)
                ix = self.accessor(p['indices']).ravel().reshape(-1, 3)
                yield self.chain(i), p['material'], pos[ix], uv[ix], nor[ix]

    def texture(self, material, out, size=512):
        mat = self.j['materials'][material]
        ref = mat.get('pbrMetallicRoughness', {}).get('baseColorTexture')
        if ref is None: ref = mat['extensions']['KHR_materials_pbrSpecularGlossiness']['diffuseTexture']
        return self.image(self.j['textures'][ref['index']]['source'], out, size)

    def image(self, index, out, size):
        v = self.j['bufferViews'][self.j['images'][index]['bufferView']]
        o = v.get('byteOffset', 0)
        im = Image.open(io.BytesIO(self.b[o:o + v['byteLength']])).convert('RGBA')
        k = min(1.0, size / max(im.size))
        im = im.resize((int(im.width * k), int(im.height * k)), Image.LANCZOS)
        a = np.array(im); solid = a[..., 3] > 100
        avg = a[solid][:, :3].mean(axis=0).astype(np.uint8)
        a[~solid, :3] = avg                 # no dark / white halos around leaves in the mipmaps
        Image.fromarray(a).save(os.path.join(OUT, out), optimize=True)
        return avg

def components(pos):
    """Splits triangles into connected pieces (leaf cards, grass blades)."""
    _, ids = np.unique(np.round(pos.reshape(-1, 3), 4), axis=0, return_inverse=True)
    ids = ids.reshape(-1, 3); par = list(range(ids.max() + 1))
    def find(a):
        while par[a] != a:
            par[a] = par[par[a]]; a = par[a]
        return a
    for t in ids:
        for v in t[1:]: par[find(v)] = find(t[0])
    groups = {}
    for i, t in enumerate(ids): groups.setdefault(find(t[0]), []).append(i)
    return [np.array(g) for g in groups.values()]

def thin(part, keep, grow):
    """Keeps a fraction of the pieces and enlarges them so the crown stays about as full."""
    pos, uv, nor = part
    comps = components(pos)
    n = max(1, int(round(len(comps) * keep)))
    pick = rng.permutation(len(comps))[:n]
    newpos, sel = [], []
    for c in pick:
        g = comps[c]; centre = pos[g].reshape(-1, 3).mean(axis=0)
        newpos.append(centre + (pos[g] - centre) * grow); sel.extend(g)
    return np.concatenate(newpos), uv[sel], nor[sel]

def widen(part, factor):
    """Fattens each grass blade across its long axis, so fewer blades still look lush."""
    pos, uv, nor = part
    pos = pos.copy()
    for g in components(pos):
        v = pos[g].reshape(-1, 3); c = v.mean(axis=0)
        axis = np.linalg.svd(v - c, full_matrices=False)[2][0]
        along = ((v - c) @ axis)[:, None] * axis
        out = c + along + (v - c - along) * factor
        out[:, 1] = np.maximum(out[:, 1], 0)
        pos[g] = out.reshape(-1, 3, 3)
    return pos, uv, nor

def trunk(height, radius, sides=5):
    pos, uv, nor = [], [], []
    for s in range(sides):
        a, b = 2 * np.pi * s / sides, 2 * np.pi * (s + 1) / sides
        p = lambda t, y, r: [np.cos(t) * r, y, np.sin(t) * r]
        q = [p(a, 0, radius), p(b, 0, radius), p(b, height, radius * .35), p(a, height, radius * .35)]
        u = [[s / sides * 2, 4], [(s + 1) / sides * 2, 4], [(s + 1) / sides * 2, 0], [s / sides * 2, 0]]
        for tri in ((0, 2, 1), (0, 3, 2)):
            pos.append([q[k] for k in tri]); uv.append([u[k] for k in tri])
            nor.append([[np.cos((a + b) / 2), 0, np.sin((a + b) / 2)]] * 3)
    return np.array(pos), np.array(uv, np.float32), np.array(nor)

def write(name, parts, height, radius, far):
    with open(os.path.join(OUT, name + '.veg'), 'wb') as f:
        f.write(b'VEG1' + struct.pack('<ff4BI', height, radius, *[int(c) for c in far], 255, len(parts)))
        for tex, (pos, uv, nor) in parts:
            n = len(pos) * 3
            rec = np.zeros(n, dtype=[('p', '<f4', 3), ('t', '<f4', 2), ('c', 'u1', 4)])
            rec['p'] = pos.reshape(-1, 3); rec['t'] = uv.reshape(-1, 2)
            lit = .6 + .4 * np.abs(nor.reshape(-1, 3) @ SUN)
            rec['c'][:, :3] = (255 * np.clip(lit, 0, 1))[:, None]; rec['c'][:, 3] = 255
            f.write(struct.pack('<32sI', tex.encode(), n) + rec.tobytes())

def normalise(parts, height):
    """Base at the origin, `height` metres tall."""
    allp = np.concatenate([p[0].reshape(-1, 3) for _, p in parts])
    lo, hi = allp.min(axis=0), allp.max(axis=0)
    base = allp[allp[:, 1] < lo[1] + .04 * (hi[1] - lo[1])].mean(axis=0)
    k = height / (hi[1] - lo[1]); off = np.array([base[0], lo[1], base[2]])
    out = [(t, ((p[0] - off) * k, p[1], p[2])) for t, p in parts]
    allp = np.concatenate([p[0].reshape(-1, 3) for _, p in out])
    return out, float(np.percentile(np.hypot(allp[:, 0], allp[:, 2]), 97))

def gather(g, key):
    groups = {}
    for chain, mat, pos, uv, nor in g.triangles():
        k = key(chain)
        groups.setdefault(k, {}).setdefault(mat, []).append((pos, uv, nor))
    return {k: {m: tuple(np.concatenate(x) for x in zip(*v)) for m, v in d.items()} for k, d in groups.items()}

def child_of(root):
    return lambda chain: chain[chain.index(root) - 1]

def picture(parts, w=256, h=512):
    """Side view of a whole tree (orthographic, textured, z-buffered) for the far-away impostor."""
    allp = np.concatenate([p[0].reshape(-1, 3) for _, p in parts])
    half, top = np.abs(allp[:, [0, 2]]).max(), allp[:, 1].max()
    colour = np.zeros((h, w, 4), np.uint8); depth = np.full((h, w), -1e30)
    for tex, (pos, uv, nor) in parts:
        t = np.array(Image.open(os.path.join(OUT, tex)).convert('RGBA'))
        th, tw = t.shape[:2]
        for tri, tuv, tn in zip(pos, uv, nor):
            x = (tri[:, 0] / half * .48 + .5) * w; y = (1 - tri[:, 1] / top * .99) * (h - 1)
            x0, x1 = max(int(x.min()), 0), min(int(x.max()) + 2, w)
            y0, y1 = max(int(y.min()), 0), min(int(y.max()) + 2, h)
            d = (y[1] - y[2]) * (x[0] - x[2]) + (x[2] - x[1]) * (y[0] - y[2])
            if abs(d) < 1e-9 or x1 <= x0 or y1 <= y0: continue
            gx, gy = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5)
            a = ((y[1] - y[2]) * (gx - x[2]) + (x[2] - x[1]) * (gy - y[2])) / d
            b = ((y[2] - y[0]) * (gx - x[2]) + (x[0] - x[2]) * (gy - y[2])) / d
            c = 1 - a - b
            z = a * tri[0, 2] + b * tri[1, 2] + c * tri[2, 2]
            u = a * tuv[0, 0] + b * tuv[1, 0] + c * tuv[2, 0]; v = a * tuv[0, 1] + b * tuv[1, 1] + c * tuv[2, 1]
            s = t[(np.floor(v * th).astype(int)) % th, (np.floor(u * tw).astype(int)) % tw]
            m = (a >= -1e-6) & (b >= -1e-6) & (c >= -1e-6) & (s[..., 3] > 90) & (z > depth[y0:y1, x0:x1])
            lit = .6 + .4 * np.abs(tn @ SUN).mean()
            depth[y0:y1, x0:x1][m] = z[m]
            colour[y0:y1, x0:x1][m] = np.dstack([np.clip(s[..., :3] * lit, 0, 255), np.full(m.shape, 255)])[m]
    return colour, float(half / .96 / top)           # quad half-width as a fraction of tree height

pictures = []

def trees(model, prefix, key, heights, materials):
    g = Glb(model)
    colours = {m: g.texture(m, f'{prefix}_{m}.png') for m in materials}
    for i, (_, mats) in enumerate(sorted(gather(g, key).items(), key=lambda kv: kv[0])):
        parts = [(f'{prefix}_{m}.png', p) for m, p in sorted(mats.items())]
        full, radius = normalise(parts, heights[i % len(heights)])
        h = heights[i % len(heights)]
        leaf_mat = max(mats)                      # leaves are the last material in all three models
        far = colours[leaf_mat] * .8
        write(f'{prefix}{i}_hi', full, h, radius, far)
        low = []
        for tex, part in full:
            if len(full) > 1 and tex != f'{prefix}_{leaf_mat}.png':
                low.append((tex, trunk(h * .7, h * .022)))
            else:
                low.append((tex, thin(part, .45, 1.4) if len(full) > 1 else thin(part, .6, 1.2)))
        write(f'{prefix}{i}_lo', low, h, radius, far)
        sparse = []
        for tex, part in full:                    # third step: very few, very big leaf cards
            if len(full) > 1 and tex != f'{prefix}_{leaf_mat}.png':
                sparse.append((tex, trunk(h * .65, h * .02, 3)))
            else:
                sparse.append((tex, thin(part, .16, 2.3) if len(full) > 1 else thin(part, .22, 1.9)))
        write(f'{prefix}{i}_sp', sparse, h, radius, far)
        pictures.append(picture(full))            # fourth step: a flat picture of the real tree
        print(prefix, i, 'tris', sum(len(p[0]) for _, p in full), '->', sum(len(p[0]) for _, p in low), 'h', h, 'r', round(radius, 1))

def grass(model, name, height):
    g = Glb(model)
    (mats,) = gather(g, lambda c: 0).values()
    (mat, part), = mats.items()
    far = g.texture(mat, name + '.png', 512)
    full, radius = normalise([(name + '.png', part)], height)
    tris = len(full[0][1][0])
    for suffix, target, grow, fat in (('hi', 300, 1.2, 2.6), ('lo', 90, 1.4, 3.6), ('far', 24, 1.6, 5.5)):
        p = widen(thin(full[0][1], min(1.0, target / tris), grow), fat)
        p = (p[0], p[1], np.zeros_like(p[2]) + [0, 1, 0])      # light blades like the ground, not edge-on
        write(f'{name}_{suffix}', [(name + '.png', p)], height, radius, far)
        print(name, suffix, len(p[0]), 'tris, r', round(radius, 2))

def litter():
    g = Glb('leaf_litters')
    (mats,) = gather(g, lambda c: 0).values()
    for m in mats: g.texture(m, f'litter_{m}.png', 512)
    allp = np.concatenate([p[0].reshape(-1, 3) for p in mats.values()])
    lo, hi = allp.min(axis=0), allp.max(axis=0)
    mid = (lo + hi) / 2; mid[1] = lo[1]
    k = 1.8 / max(hi[0] - lo[0], hi[2] - lo[2])
    parts = [(f'litter_{m}.png', ((p[0] - mid) * k, p[1], p[2])) for m, p in mats.items()]
    write('litter', parts, float((hi[1] - lo[1]) * k), .9, (120, 80, 40))
    print('litter size', np.round((hi - lo) * k, 2))

os.makedirs(OUT, exist_ok=True)
trees('coniferous_tree', 'conifer', child_of('GLTF_SceneRootNode'), [15, 13, 17], [0, 1])
trees('oak_trees', 'oak', child_of('RootNode'), [10, 7, 13], [0, 1])   # sorted: medium, small, large
trees('normal_street_tree', 'street', child_of('RootNode'), [8, 7.5], [0])
grass('fresh_grass', 'grass_fresh', .5)
grass('dried_top_layer_grass', 'grass_dried', .42)
litter()

# Impostor atlas: 4 x 2 tiles, in the same order as veg::Variant.
atlas = np.zeros((1024, 1024, 4), np.uint8)
for i, (tile, _) in enumerate(pictures):
    solid = tile[..., 3] > 0
    tile[~solid, :3] = tile[solid][:, :3].mean(axis=0)       # no dark halos in the mipmaps
    atlas[(i // 4) * 512:(i // 4 + 1) * 512, (i % 4) * 256:(i % 4 + 1) * 256] = tile
Image.fromarray(atlas).save(os.path.join(OUT, 'impostors.png'), optimize=True)
open(os.path.join(OUT, 'impostors.txt'), 'w').write(' '.join(f'{a:.4f}' for _, a in pictures) + '\n')

road = Glb('low_road')
road.image(2, 'road_main.png', 512)
road.image(0, 'road_worn.png', 512)
