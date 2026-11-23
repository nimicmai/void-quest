#!/usr/bin/env python3
"""Convert a PC Beat Saber platform (.plat) into a Void .qplat.

Usage: plat2qplat.py input.plat [output.qplat] [--budget N] [--max-texture N] [--no-merge] [--no-decimate]
"""
from __future__ import annotations
import io
import json
import math
import struct
from pathlib import Path
import numpy as np
import UnityPy
from UnityPy.helpers.MeshHelper import MeshHandler
FORMAT_VERSION = 1
MAX_TEXTURE = 1024
TRIANGLE_BUDGET = 100000

def _box():
    v, n, uv, t = ([], [], [], [])
    faces = [((1, 0, 0), (0, 0, 1), (0, 1, 0)), ((-1, 0, 0), (0, 0, -1), (0, 1, 0)), ((0, 1, 0), (1, 0, 0), (0, 0, 1)), ((0, -1, 0), (1, 0, 0), (0, 0, -1)), ((0, 0, 1), (-1, 0, 0), (0, 1, 0)), ((0, 0, -1), (1, 0, 0), (0, 1, 0))]
    for nrm, u, w in faces:
        base = len(v)
        for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            v.append(tuple((0.5 * nrm[i] + 0.5 * a * u[i] + 0.5 * b * w[i] for i in range(3))))
            n.append(nrm)
            uv.append(((a + 1) / 2, (b + 1) / 2))
        t += [base, base + 2, base + 1, base, base + 3, base + 2]
    return (v, n, uv, t)

def _quad():
    v = [(-0.5, -0.5, 0), (0.5, -0.5, 0), (-0.5, 0.5, 0), (0.5, 0.5, 0)]
    return (v, [(0, 0, -1)] * 4, [(0, 0), (1, 0), (0, 1), (1, 1)], [0, 3, 1, 3, 0, 2])

def _plane():
    v, n, uv, t = ([], [], [], [])
    for z in range(11):
        for x in range(11):
            v.append((5 - x, 0, 5 - z))
            n.append((0, 1, 0))
            uv.append((1 - x / 10, 1 - z / 10))
    for z in range(10):
        for x in range(10):
            a = z * 11 + x
            t += [a, a + 1, a + 11, a + 1, a + 12, a + 11]
    return (v, n, uv, t)

def _lathe(profile, segments=24):
    v, n, uv, t = ([], [], [], [])
    rows = len(profile)
    for i, (r, y, ny) in enumerate(profile):
        for j in range(segments + 1):
            a = 2 * math.pi * j / segments
            x, z = (math.cos(a), math.sin(a))
            v.append((r * x, y, r * z))
            nr = math.sqrt(max(0.0, 1 - ny * ny))
            n.append((nr * x, ny, nr * z))
            uv.append((j / segments, i / (rows - 1)))
    for i in range(rows - 1):
        for j in range(segments):
            a, b = (i * (segments + 1) + j, (i + 1) * (segments + 1) + j)
            t += [a, b, a + 1, a + 1, b, b + 1]
    return (v, n, uv, t)

def _sphere():
    prof = []
    for i in range(17):
        th = math.pi * i / 16 - math.pi / 2
        prof.append((0.5 * math.cos(th), 0.5 * math.sin(th), math.sin(th)))
    return _lathe(prof)

def _cylinder():
    v, n, uv, t = _lathe([(0.5, -1, 0), (0.5, 1, 0)])
    for y, ny in ((1, 1), (-1, -1)):
        c = len(v)
        v.append((0, y, 0))
        n.append((0, ny, 0))
        uv.append((0.5, 0.5))
        for j in range(25):
            a = 2 * math.pi * j / 24
            v.append((0.5 * math.cos(a), y, 0.5 * math.sin(a)))
            n.append((0, ny, 0))
            uv.append((0.5 + 0.5 * math.cos(a), 0.5 + 0.5 * math.sin(a)))
        for j in range(24):
            t += [c, c + 2 + j, c + 1 + j] if ny > 0 else [c, c + 1 + j, c + 2 + j]
    return (v, n, uv, t)

def _capsule():
    prof = []
    for i in range(9):
        th = math.pi / 2 * i / 8 - math.pi / 2
        prof.append((0.5 * math.cos(th), -0.5 + 0.5 * math.sin(th), math.sin(th)))
    for i in range(9):
        th = math.pi / 2 * i / 8
        prof.append((0.5 * math.cos(th), 0.5 + 0.5 * math.sin(th), math.sin(th)))
    return _lathe(prof)
BUILTIN_MESHES = {10202: ('Cube', _box), 10206: ('Cylinder', _cylinder), 10207: ('Sphere', _sphere), 10208: ('Capsule', _capsule), 10209: ('Plane', _plane), 10210: ('Quad', _quad)}

class Blob:

    def __init__(self) -> None:
        self.buf = bytearray()

    def add(self, data: bytes) -> list[int]:
        while len(self.buf) % 4:
            self.buf.append(0)
        off = len(self.buf)
        self.buf += data
        return [off, len(data)]



def color(c) -> list[float]:
    if c is None:
        return [1.0, 1.0, 1.0, 1.0]
    if isinstance(c, dict):
        return [float(c.get(k, 1.0)) for k in ('r', 'g', 'b', 'a')]
    return [float(c.r), float(c.g), float(c.b), float(c.a)]

def saved_props(tt: dict) -> tuple[dict, dict, dict]:
    props = tt.get('m_SavedProperties', {})

    def as_dict(entries):
        out = {}
        for e in entries or []:
            if isinstance(e, (list, tuple)) and len(e) == 2:
                out[e[0]] = e[1]
            elif isinstance(e, dict) and 'first' in e:
                out[e['first']] = e['second']
        return out
    return (as_dict(props.get('m_TexEnvs')), as_dict(props.get('m_Floats')), as_dict(props.get('m_Colors')))

class Converter:

    def __init__(self, path: Path) -> None:
        self.env = UnityPy.load(str(path))
        self.by_id = {o.path_id: o for o in self.env.objects}
        self.blob = Blob()
        self.meshes: list[dict] = []
        self.mesh_index: dict[int, int] = {}
        self.materials: list[dict] = []
        self.material_index: dict[int, int] = {}
        self.textures: list[dict] = []
        self.texture_index: dict[int, int] = {}
        self.objects: list[dict] = []
        self.object_index: dict[int, int] = {}
        self.warnings: list[str] = []
        self.shaders_seen: set[str] = set()

    def obj(self, pptr):
        if pptr is None:
            return None
        pid = pptr.get('m_PathID') if isinstance(pptr, dict) else getattr(pptr, 'path_id', None)
        if not pid:
            return None
        return self.by_id.get(pid)

    def script_name(self, mono_tt: dict) -> str | None:
        s = self.obj(mono_tt.get('m_Script'))
        if s is None:
            return None
        st = s.read_typetree()
        return st.get('m_ClassName')

    def texture(self, pptr) -> int:
        o = self.obj(pptr)
        if o is None or o.type.name != 'Texture2D':
            return -1
        if o.path_id in self.texture_index:
            return self.texture_index[o.path_id]
        try:
            tex = o.read()
            entry = {'name': tex.m_Name, 'image': tex.image}
        except Exception as e:
            self.warnings.append(f'texture {o.path_id}: {e}')
            return -1
        self.textures.append(entry)
        self.texture_index[o.path_id] = len(self.textures) - 1
        return self.texture_index[o.path_id]

    def material(self, pptr) -> int:
        o = self.obj(pptr)
        if o is None:
            return -1
        if o.path_id in self.material_index:
            return self.material_index[o.path_id]
        tt = o.read_typetree()
        name = tt.get('m_Name', '')
        shader_name = ''
        sh = self.obj(tt.get('m_Shader'))
        if sh is not None:
            try:
                s = sh.read()
                pf = getattr(s, 'm_ParsedForm', None)
                shader_name = pf.m_Name if pf is not None else getattr(s, 'm_Name', '')
            except Exception:
                shader_name = '?'
        self.shaders_seen.add(shader_name)
        texs, flts, cols = saved_props(tt)
        kind = {'_dark_replace': 'dark', '_glow_replace': 'glow', '_transparent_glow_replace': 'transparent_glow'}.get(name, 'custom')
        main_tex = -1
        for key in ('_MainTex', '_BaseMap', '_Tex', '_Albedo'):
            if key in texs:
                main_tex = self.texture(texs[key].get('m_Texture') if isinstance(texs[key], dict) else None)
                if main_tex >= 0:
                    break
        c = cols.get('_Color') or cols.get('_BaseColor') or cols.get('_TintColor')
        emission = cols.get('_EmissionColor')
        keywords = tt.get('m_ShaderKeywords') or ' '.join(tt.get('m_ValidKeywords') or [])
        entry = {'name': name, 'kind': kind, 'shader': shader_name, 'color': color(c), 'emission': color(emission) if emission is not None and '_EMISSION' in (keywords or '') else None, 'texture': main_tex, 'transparent': bool(tt.get('m_CustomRenderQueue', -1) >= 3000 or flts.get('_Mode', 0) >= 2 or 'Transparent' in shader_name)}
        self.materials.append(entry)
        self.material_index[o.path_id] = len(self.materials) - 1
        return self.material_index[o.path_id]

    def dark_material(self) -> int:
        if 'dark' not in self.material_index:
            self.materials.append({'name': 'mirror', 'kind': 'dark', 'shader': '', 'color': [0.0, 0.0, 0.0, 1.0], 'emission': None, 'texture': -1, 'transparent': False})
            self.material_index['dark'] = len(self.materials) - 1
        return self.material_index['dark']

    def builtin_mesh(self, path_id: int) -> int:
        key = -path_id
        if key in self.mesh_index:
            return self.mesh_index[key]
        gen = BUILTIN_MESHES.get(path_id)
        if gen is None:
            self.warnings.append(f'built-in mesh {path_id} unknown')
            return -1
        name, (verts, normals, uvs, tris) = (gen[0], gen[1]())
        entry = {'name': name, 'v': np.array(verts, np.float32), 'n': np.array(normals, np.float32), 'uv': np.array(uvs, np.float32), 'c': None, 'subs': [np.array(tris, np.int64)]}
        self.meshes.append(entry)
        self.mesh_index[key] = len(self.meshes) - 1
        return self.mesh_index[key]

    def mesh(self, pptr) -> int:
        if isinstance(pptr, dict) and pptr.get('m_FileID', 0) != 0 and pptr.get('m_PathID'):
            return self.builtin_mesh(pptr['m_PathID'])
        o = self.obj(pptr)
        if o is None:
            return -1
        if o.path_id in self.mesh_index:
            return self.mesh_index[o.path_id]
        m = o.read()
        h = MeshHandler(m)
        h.process()
        verts = h.m_Vertices or []
        n = len(verts)
        if n == 0:
            self.warnings.append(f'mesh {m.m_Name}: no vertices')
            return -1
        entry = {'name': m.m_Name, 'v': np.array([v[:3] for v in verts], np.float32), 'n': None, 'uv': None, 'c': None, 'subs': []}
        if h.m_Normals and len(h.m_Normals) == n:
            entry['n'] = np.array([v[:3] for v in h.m_Normals], np.float32)
        if h.m_UV0 and len(h.m_UV0) == n:
            entry['uv'] = np.array([v[:2] for v in h.m_UV0], np.float32)
        if h.m_Colors and len(h.m_Colors) == n:
            entry['c'] = np.array([v[:4] for v in h.m_Colors], np.float32)
        for tri in h.get_triangles():
            entry['subs'].append(np.array([i for t in tri for i in t], np.int64))
        self.meshes.append(entry)
        self.mesh_index[o.path_id] = len(self.meshes) - 1
        return self.mesh_index[o.path_id]

    def add_object(self, go_obj, parent: int) -> int:
        if go_obj.path_id in self.object_index:
            return self.object_index[go_obj.path_id]
        go = go_obj.read_typetree()
        idx = len(self.objects)
        self.object_index[go_obj.path_id] = idx
        entry: dict = {'name': go.get('m_Name', ''), 'parent': parent, 'active': bool(go.get('m_IsActive', 1)), 'layer': go.get('m_Layer', 0)}
        self.objects.append(entry)
        transform = None
        comps = []
        for c in go.get('m_Component', []):
            ptr = c.get('component') if isinstance(c, dict) else c
            co = self.obj(ptr)
            if co is not None:
                comps.append(co)
        mono_later = []
        for co in comps:
            t = co.type.name
            if t in ('Transform', 'RectTransform'):
                transform = co.read_typetree()
            elif t == 'MeshFilter':
                entry['mesh'] = self.mesh(co.read_typetree().get('m_Mesh'))
            elif t == 'MeshRenderer':
                rt = co.read_typetree()
                entry['materials'] = [self.material(p) for p in rt.get('m_Materials', [])]
                entry['rendererEnabled'] = bool(rt.get('m_Enabled', 1))
            elif t == 'SkinnedMeshRenderer':
                rt = co.read_typetree()
                entry['mesh'] = self.mesh(rt.get('m_Mesh'))
                entry['materials'] = [self.material(p) for p in rt.get('m_Materials', [])]
                self.warnings.append(f"{entry['name']}: skinned mesh drawn in bind pose")
            elif t == 'MonoBehaviour':
                mono_later.append(co)
            elif t in ('Light', 'ParticleSystem', 'ParticleSystemRenderer', 'Animator', 'Animation', 'AudioSource', 'LineRenderer', 'TrailRenderer', 'SpriteRenderer'):
                self.warnings.append(f"{entry['name']}: {t} not supported yet")
        if transform is not None:
            p, r, s = (transform['m_LocalPosition'], transform['m_LocalRotation'], transform['m_LocalScale'])
            entry['pos'] = [p['x'], p['y'], p['z']]
            entry['rot'] = [r['x'], r['y'], r['z'], r['w']]
            entry['scale'] = [s['x'], s['y'], s['z']]
        for co in mono_later:
            self.add_behaviour(entry, co)
        if transform is not None:
            for child in transform.get('m_Children', []):
                ct = self.obj(child)
                if ct is None:
                    continue
                cgo = self.obj(ct.read_typetree().get('m_GameObject'))
                if cgo is not None:
                    self.add_object(cgo, idx)
        return idx

    def add_behaviour(self, entry: dict, co) -> None:
        try:
            tt = co.read_typetree()
        except Exception as e:
            self.warnings.append(f"{entry['name']}: unreadable script ({e})")
            return
        name = self.script_name(tt)
        if name == 'CustomPlatform':
            self.info = {'name': tt.get('platName', ''), 'author': tt.get('platAuthor', ''), 'hide': {k: bool(v) for k, v in tt.items() if k.startswith('hide')}}
        elif name == 'TubeLight':
            entry['tube'] = {'width': tt.get('width', 0.5), 'length': tt.get('length', 1.0), 'center': tt.get('center', 0.5), 'color': color(tt.get('color')), 'lightsID': int(tt.get('lightsID', 0)), 'alpha': tt.get('colorAlphaMultiplier', 1.0)}
        elif name == 'TrackRings':
            prefab = self.obj(tt.get('trackLaneRingPrefab'))
            entry['rings'] = {'prefabGo': prefab.path_id if prefab is not None else None, 'count': int(tt.get('ringCount', 10)), 'step': tt.get('ringPositionStep', 2.0), 'rotation': bool(tt.get('useRotationEffect', 0)), 'rotationEvent': int(tt.get('rotationSongEventType', 8)), 'rotationStep': tt.get('rotationStep', 5.0), 'flexy': tt.get('rotationFlexySpeed', 1.0), 'startAngle': tt.get('startupRotationAngle', 0.0), 'startStep': tt.get('startupRotationStep', 10.0)}
        elif name == 'TrackMirror':
            entry['materials'] = [self.dark_material()] * max(1, len(entry.get('materials') or []))
            self.warnings.append(f"{entry['name']}: mirror drawn as dark floor")
        elif name in ('TextMeshPro', 'TextMeshProUGUI'):
            entry.pop('mesh', None)
            entry.pop('materials', None)
            self.warnings.append(f"{entry['name']}: text skipped")
        elif name in ('ProBuilderMesh', 'ProBuilderShape', 'PolyShape'):
            pass
        elif name is not None:
            self.warnings.append(f"{entry['name']}: {name} not supported yet")

    def convert(self) -> tuple[dict, bytes]:
        self.info = {'name': '', 'author': '', 'hide': {}}
        root = None
        for o in self.env.objects:
            if o.type.name != 'MonoBehaviour':
                continue
            try:
                tt = o.read_typetree()
            except Exception:
                continue
            if self.script_name(tt) == 'CustomPlatform':
                root = self.obj(tt.get('m_GameObject'))
                break
        if root is None:
            raise SystemExit('no CustomPlatform component found: is this a platform?')
        self.add_object(root, -1)
        for e in list(self.objects):
            r = e.get('rings')
            if r and r.get('prefabGo') is not None:
                go = self.by_id.get(r['prefabGo'])
                idx = self.add_object(go, -1) if go is not None else -1
                r['prefab'] = idx
                del r['prefabGo']
                if idx >= 0 and self.objects[idx]['parent'] == -1:
                    self.objects[idx]['template'] = True
        return {'format': FORMAT_VERSION, **self.info, 'meshes': self.meshes, 'materials': self.materials, 'textures': self.textures, 'objects': self.objects, 'warnings': sorted(set(self.warnings))}

def quat_matrix(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]], np.float64)

def local_matrix(o):
    m = np.eye(4)
    if 'pos' in o:
        m[:3, :3] = quat_matrix(o['rot']) @ np.diag(o['scale'])
        m[:3, 3] = o['pos']
    return m

def mesh_tris(m) -> int:
    return sum((len(sub) for sub in m['subs'])) // 3

def stats(doc) -> dict:
    objs = doc['objects']
    mult = [1] * len(objs)
    skip = [False] * len(objs)
    for i, o in enumerate(objs):
        r = o.get('rings')
        if r and r.get('prefab', -1) >= 0:
            p = r['prefab']
            for j in subtree(objs, p):
                mult[j] = r['count']
    for i, o in enumerate(objs):
        if o.get('template') and mult[i] == 1:
            for j in subtree(objs, i):
                skip[j] = True
    tris = calls = 0
    for i, o in enumerate(objs):
        if skip[i] or o.get('mesh', -1) < 0:
            continue
        m = doc['meshes'][o['mesh']]
        tris += mesh_tris(m) * mult[i]
        calls += max(1, len(m['subs'])) * mult[i]
    return {'triangles': tris, 'drawCalls': calls}

def subtree(objs, root) -> list[int]:
    children = {}
    for i, o in enumerate(objs):
        children.setdefault(o['parent'], []).append(i)
    stack = [root]
    out = []
    while stack:
        k = stack.pop()
        out.append(k)
        stack += children.get(k, [])
    return out

def merge_static(doc) -> int:
    objs, meshes = (doc['objects'], doc['meshes'])
    n = len(objs)
    world = [None] * n
    for i, o in enumerate(objs):
        p = o['parent']
        world[i] = (world[p] if p >= 0 else np.eye(4)) @ local_matrix(o)
    dynamic = set()
    for i, o in enumerate(objs):
        if o.get('tube') or o.get('rings') or o.get('template') or (not o.get('active', True)):
            dynamic.update(subtree(objs, i))
        r = o.get('rings')
        if r and r.get('prefab', -1) >= 0:
            dynamic.update(subtree(objs, r['prefab']))
    groups: dict[int, list] = {}
    merged_objects = 0
    uses: dict[int, int] = {}
    for i, o in enumerate(objs):
        if i not in dynamic and o.get('mesh', -1) >= 0:
            uses[o['mesh']] = uses.get(o['mesh'], 0) + 1
    for i, o in enumerate(objs):
        if i in dynamic or o.get('mesh', -1) < 0 or (not o.get('rendererEnabled', True)):
            continue
        m = meshes[o['mesh']]
        if uses[o['mesh']] > 1 and len(m['v']) > 4000:
            continue
        mats = o.get('materials') or []
        if not mats:
            continue
        w = world[i]
        nm = np.linalg.pinv(w[:3, :3]).T
        v = m['v'].astype(np.float64) @ w[:3, :3].T + w[:3, 3]
        nrm = None
        if m['n'] is not None:
            nrm = m['n'].astype(np.float64) @ nm.T
            nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-09)
        flip = np.linalg.det(w[:3, :3]) < 0
        for k, sub in enumerate(m['subs']):
            mat = mats[min(k, len(mats) - 1)]
            idx = sub.reshape(-1, 3)
            if flip:
                idx = idx[:, ::-1]
            groups.setdefault(mat, []).append((v, nrm, m['uv'], m['c'], idx))
        del o['mesh']
        o.pop('materials', None)
        merged_objects += 1
    for mat, parts in groups.items():
        chunk, count = ([], 0)

        def flush():
            if not chunk:
                return
            vs, ns, uvs, cs, tri = ([], [], [], [], [])
            base = 0
            want_n = all((p[1] is not None for p in chunk))
            want_uv = any((p[2] is not None for p in chunk))
            want_c = any((p[3] is not None for p in chunk))
            for v, nrm, uv, c, idx in chunk:
                used = np.unique(idx)
                remap = np.full(len(v), -1, np.int64)
                remap[used] = np.arange(len(used)) + base
                vs.append(v[used])
                tri.append(remap[idx].reshape(-1))
                if want_n:
                    ns.append(nrm[used])
                if want_uv:
                    uvs.append(uv[used] if uv is not None else np.zeros((len(used), 2)))
                if want_c:
                    cs.append(c[used] if c is not None else np.ones((len(used), 4)))
                base += len(used)
            meshes.append({'name': f'Merged {mat}', 'v': np.concatenate(vs).astype(np.float32), 'n': np.concatenate(ns).astype(np.float32) if want_n else None, 'uv': np.concatenate(uvs).astype(np.float32) if want_uv else None, 'c': np.concatenate(cs).astype(np.float32) if want_c else None, 'subs': [np.concatenate(tri)]})
            objs.append({'name': f'Merged {mat}', 'parent': -1, 'active': True, 'layer': 0, 'mesh': len(meshes) - 1, 'materials': [mat]})
            chunk.clear()
        for part in parts:
            chunk.append(part)
            count += len(part[0])
            if count > 500000:
                flush()
                count = 0
        flush()
    return merged_objects

def prune_meshes(doc) -> None:
    used = sorted({o['mesh'] for o in doc['objects'] if o.get('mesh', -1) >= 0})
    remap = {old: new for new, old in enumerate(used)}
    doc['meshes'] = [doc['meshes'][i] for i in used]
    for o in doc['objects']:
        if o.get('mesh', -1) >= 0:
            o['mesh'] = remap[o['mesh']]

def prune_materials(doc) -> None:
    used = sorted({m for o in doc['objects'] for m in o.get('materials') or [] if m >= 0})
    remap = {old: new for new, old in enumerate(used)}
    doc['materials'] = [doc['materials'][i] for i in used]
    for o in doc['objects']:
        if o.get('materials'):
            o['materials'] = [remap.get(m, -1) for m in o['materials']]
    tex = sorted({m['texture'] for m in doc['materials'] if m['texture'] >= 0})
    tremap = {old: new for new, old in enumerate(tex)}
    doc['textures'] = [doc['textures'][i] for i in tex]
    for m in doc['materials']:
        m['texture'] = tremap.get(m['texture'], -1)

def decimate_mesh(m, ratio: float) -> None:
    import pyfqmr
    from scipy.spatial import cKDTree
    new_v, new_n, new_uv, new_c, new_subs = ([], [], [], [], [])
    base = 0
    tree = cKDTree(m['v'])
    for sub in m['subs']:
        idx = sub.reshape(-1, 3)
        used = np.unique(idx)
        local = np.full(len(m['v']), -1, np.int64)
        local[used] = np.arange(len(used))
        sv, sf = (m['v'][used].astype(np.float64), local[idx])
        target = max(4, int(len(sf) * ratio))
        if len(sf) > 64 and target < len(sf):
            s = pyfqmr.Simplify()
            s.setMesh(sv, sf.astype(np.int32))
            s.simplify_mesh(target_count=target, aggressiveness=7, preserve_border=False, verbose=False)
            dv, df, _ = s.getMesh()
        else:
            dv, df = (sv, sf)
        _, near = tree.query(dv)
        new_v.append(dv.astype(np.float32))
        if m['n'] is not None:
            new_n.append(m['n'][near])
        if m['uv'] is not None:
            new_uv.append(m['uv'][near])
        if m['c'] is not None:
            new_c.append(m['c'][near])
        new_subs.append(np.asarray(df, np.int64).reshape(-1) + base)
        base += len(dv)
    m['v'] = np.concatenate(new_v)
    m['n'] = np.concatenate(new_n) if new_n else None
    m['uv'] = np.concatenate(new_uv) if new_uv else None
    m['c'] = np.concatenate(new_c) if new_c else None
    m['subs'] = new_subs

def decimate_to_budget(doc, budget: int) -> None:
    for _ in range(3):
        total = stats(doc)['triangles']
        if total <= budget:
            return
        ratio = budget / total * 0.97
        for m in doc['meshes']:
            if mesh_tris(m) > 64:
                decimate_mesh(m, ratio)

def serialize(doc, max_texture: int) -> tuple[dict, bytes]:
    blob = Blob()
    out = dict(doc)
    meshes = []
    for m in doc['meshes']:
        e = {'name': m['name'], 'vertexCount': int(len(m['v'])), 'vertices': blob.add(np.ascontiguousarray(m['v'], '<f4').tobytes())}
        if m['n'] is not None:
            e['normals'] = blob.add(np.ascontiguousarray(m['n'], '<f4').tobytes())
        if m['uv'] is not None:
            e['uv0'] = blob.add(np.ascontiguousarray(m['uv'], '<f4').tobytes())
        if m['c'] is not None:
            e['colors'] = blob.add(np.ascontiguousarray(m['c'], '<f4').tobytes())
        e['submeshes'] = [blob.add(np.ascontiguousarray(s, '<u4').tobytes()) + [int(len(s))] for s in m['subs']]
        meshes.append(e)
    out['meshes'] = meshes
    textures = []
    for t in doc['textures']:
        img = t['image']
        if max(img.size) > max_texture:
            k = max_texture / max(img.size)
            img = img.resize((max(1, int(img.width * k)), max(1, int(img.height * k))))
        buf = io.BytesIO()
        img.save(buf, format='PNG', optimize=True)
        textures.append({'name': t['name'], 'png': blob.add(buf.getvalue()), 'w': img.width, 'h': img.height})
    out['textures'] = textures
    return (out, bytes(blob.buf))

def write_qplat(path: Path, doc: dict, blob: bytes) -> None:
    js = json.dumps(doc, separators=(',', ':')).encode('utf-8')
    with open(path, 'wb') as f:
        f.write(b'QPLT')
        f.write(struct.pack('<II', FORMAT_VERSION, len(js)))
        f.write(js)
        f.write(blob)

def main() -> None:
    import argparse
    ap = argparse.ArgumentParser(description='Convert a PC custom platform (.plat) into a Void .qplat.')
    ap.add_argument('input')
    ap.add_argument('output', nargs='?')
    ap.add_argument('--budget', type=int, default=TRIANGLE_BUDGET, help=f'triangle budget; bigger platforms are simplified (default {TRIANGLE_BUDGET})')
    ap.add_argument('--max-texture', type=int, default=512, help='largest texture side in pixels (default 512)')
    ap.add_argument('--no-merge', action='store_true', help='keep every object separate')
    ap.add_argument('--no-decimate', action='store_true', help='never simplify meshes')
    args = ap.parse_args()
    src = Path(args.input)
    dst = Path(args.output) if args.output else src.with_suffix('.qplat')
    conv = Converter(src)
    doc = conv.convert()
    before = stats(doc)
    merged = 0 if args.no_merge else merge_static(doc)
    prune_meshes(doc)
    prune_materials(doc)
    if not args.no_decimate:
        decimate_to_budget(doc, args.budget)
    after = stats(doc)
    doc['stats'] = after
    out, blob = serialize(doc, args.max_texture)
    write_qplat(dst, out, blob)
    print(f"{out['name']!r} by {out['author']!r} -> {dst.name} ({dst.stat().st_size // 1024} KB)")
    print(f"  triangles {before['triangles']:,} -> {after['triangles']:,}   draw calls {before['drawCalls']:,} -> {after['drawCalls']:,}   ({merged} objects merged)")
    print(f"  {len(out['materials'])} materials, {len(out['textures'])} textures (max {args.max_texture}px), {sum((1 for o in out['objects'] if 'tube' in o))} tube lights, {sum((1 for o in out['objects'] if 'rings' in o))} ring sets")
    print('  shaders:', ', '.join(sorted(conv.shaders_seen)) or '-')
    if after['triangles'] > args.budget:
        print(f"  WARNING: still {after['triangles']:,} triangles, over the {args.budget:,} budget")
    for w in out['warnings'][:10]:
        print('  note:', w)
if __name__ == '__main__':
    main()
