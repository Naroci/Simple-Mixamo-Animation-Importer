"""Bind skeletal channels in glTF's Y-up coordinate system."""
from collections import defaultdict
import hashlib
import json
import re

import numpy as np
from mathutils import Matrix, Vector, Quaternion


def bone_key(name):
    return re.sub(r'^mixamorig\d*', '', re.sub('[^a-z0-9]', '', name.split(':')[-1].lower()))


def quat(data):
    x, y, z, w = data
    return Quaternion((w, x, y, z))


def trs(node):
    if 'matrix' in node:
        return Matrix(np.array(node['matrix']).reshape(4, 4).T.tolist())
    return Matrix.LocRotScale(Vector(node.get('translation', (0, 0, 0))),
                              quat(node.get('rotation', (0, 0, 0, 1))),
                              Vector(node.get('scale', (1, 1, 1))))


class Rig:
    def __init__(self, doc):
        self.nodes = doc.get('nodes', [])
        self.joints = sorted({i for skin in doc.get('skins', []) for i in skin['joints']})
        if not self.joints:
            raise ValueError("No skeleton found")
        self.parent = {c: p for p, n in enumerate(self.nodes) for c in n.get('children', [])}
        self.local = [trs(n) for n in self.nodes]
        self.world = {}
        def visit(i):
            if i not in self.world:
                p = self.parent.get(i)
                self.world[i] = self.local[i] if p is None else visit(p) @ self.local[i]
            return self.world[i]
        for i in self.joints:
            visit(i)
        self.keys = defaultdict(list)
        for i in self.joints:
            self.keys[bone_key(self.name(i))].append(i)
        signature = [(i, self.name(i), self.parent.get(i)) for i in self.joints]
        self.signature = hashlib.sha256(json.dumps(signature).encode()).hexdigest()

    def name(self, i):
        return self.nodes[i].get('name', f'Joint {i}')


REQUIRED = ('hips', 'spine', 'head', 'leftupleg', 'rightupleg', 'leftleg', 'rightleg',
            'leftfoot', 'rightfoot', 'leftarm', 'rightarm', 'leftforearm', 'rightforearm')


def binding(source, target, overrides):
    mapping = {}
    for i in source.joints:
        candidates = target.keys[bone_key(source.name(i))]
        if len(candidates) == 1:
            mapping[i] = candidates[0]
    for key, value in overrides.items():
        i, j = int(key), int(value)
        if i in source.joints:
            if j in target.joints:
                mapping[i] = j
            else:
                mapping.pop(i, None)
    problems = []
    for key in REQUIRED:
        if not any(i in mapping for i in source.keys[key]) and not any(j in target.keys[key] for j in mapping.values()):
            problems.append(key)
    if len(set(mapping.values())) != len(mapping):
        problems.append("Multiple source bones use one target")
    for i, j in mapping.items():
        p = source.parent.get(i)
        while p is not None and p not in mapping:
            p = source.parent.get(p)
        if p is None:
            continue
        q = target.parent.get(j)
        while q is not None and q != mapping[p]:
            q = target.parent.get(q)
        if q is None:
            problems.append(source.name(i))
    return mapping, problems


def xyzw(q):
    return np.array([q.x, q.y, q.z, q.w])


def multiply(a, b):
    xyz = a[..., 3:] * b[..., :3] + b[..., 3:] * a[..., :3] + np.cross(a[..., :3], b[..., :3])
    w = a[..., 3:] * b[..., 3:] - (a[..., :3] * b[..., :3]).sum(axis=-1, keepdims=True)
    return np.concatenate((xyz, w), axis=-1)


def transfer(src, dst, source, target, mapping, animation):
    # Use the matched anatomy even when a saved mapping supplies custom bone names.
    anatomical = {}
    for i, j in mapping.items():
        key = bone_key(source.name(i))
        if key not in REQUIRED:
            key = bone_key(target.name(j))
        anatomical[key] = (i, j)
    def basis(rig, side):
        def point(k):
            return rig.world[anatomical[k][side]].translation
        x = (point('leftupleg')-point('rightupleg')).normalized()
        y = (point('head')-point('hips')).normalized()
        z = x.cross(y).normalized()
        if z.length < 0.9:
            raise ValueError("Cannot determine the rest-pose axes")
        length = (point('leftupleg')-point('leftleg')).length + (point('leftleg')-point('leftfoot')).length
        return Matrix((x, z.cross(x), z)).transposed().to_quaternion(), length
    sframe, slength = basis(source, 0)
    tframe, tlength = basis(target, 1)
    orientation = tframe @ sframe.inverted()
    ratio = tlength / slength
    # Mixamo normally stores motion on Hips. Some multi-take files also animate
    # its armature object, which lives outside the skin joint list.
    mapping = dict(mapping)
    si, ti = anatomical['hips']
    while si in source.parent and ti in target.parent:
        si, ti = source.parent[si], target.parent[ti]
        if si not in source.joints and ti not in target.joints:
            mapping[si] = ti
    times, channels, samplers = {}, [], []
    for ch in animation['channels']:
        i = ch['target'].get('node')
        path = ch['target']['path']
        if i not in mapping or path not in ('rotation', 'translation', 'scale'):
            continue
        j = mapping[i]
        sampler = animation['samplers'][ch['sampler']]
        vals = src.array(sampler['output']).astype(float)
        cubic = sampler.get('interpolation') == 'CUBICSPLINE'
        keys = slice(1, None, 3) if cubic else slice(None)
        sparent = source.world.get(source.parent.get(i), Matrix.Identity(4))
        tparent = target.world.get(target.parent.get(j), Matrix.Identity(4))
        st, sr, ss = source.local[i].decompose()
        tt, tr, ts = target.local[j].decompose()
        target_node = dst.doc['nodes'][j]
        if 'matrix' in target_node:
            del target_node['matrix']
            target_node.update(translation=list(tt), rotation=xyzw(tr).tolist(), scale=list(ts))
        if path == 'rotation':
            correction = tparent.to_quaternion().inverted() @ orientation @ sparent.to_quaternion()
            vals = multiply(multiply(xyzw(correction), vals), xyzw(sr.inverted() @ correction.inverted() @ tr))
            vals[keys] /= np.linalg.norm(vals[keys], axis=1, keepdims=True)
        elif path == 'translation':
            change = tparent.to_3x3().inverted() @ orientation.to_matrix() @ sparent.to_3x3()
            vals[keys] -= np.array(st)
            vals = vals @ np.array(change).T * ratio
            vals[keys] += np.array(tt)
        else:
            vals *= np.array(ts) / np.array(ss)
        key = sampler['input']
        if key not in times:
            times[key] = dst.append(src.array(key), is_time=True)
        channels.append(dict(sampler=len(samplers), target=dict(node=j, path=path)))
        samplers.append(dict(input=times[key], output=dst.append(vals),
                             interpolation=sampler.get('interpolation', 'LINEAR')))
    if not channels:
        raise ValueError("This take contains no animation for the target skeleton")
    return dict(channels=channels, samplers=samplers)
