"""Read a self-contained glTF document and append animation accessors."""
import json
import struct
from pathlib import Path

import numpy as np
from assets import pack
import base64


class Glb:
    def __init__(self, path):
        if Path(path).suffix.lower() == '.gltf':
            self.doc, self.bin = pack(Path(path))
            return
        data = Path(path).read_bytes()
        if len(data) < 28 or struct.unpack_from("<4sII", data) != (b"glTF", 2, len(data)):
            raise ValueError("Invalid GLB 2.0 file")
        size, kind = struct.unpack_from("<I4s", data, 12)
        if kind != b"JSON":
            raise ValueError("Missing GLB document")
        self.doc = json.loads(data[20:20 + size])
        offset = 20 + size
        length, kind = struct.unpack_from("<I4s", data, offset)
        if kind != b"BIN\0" or length != len(data) - offset - 8:
            raise ValueError("Missing GLB binary buffer")
        self.bin = bytearray(data[offset + 8:])
        if any('uri' in item for key in ('images', 'buffers') for item in self.doc.get(key, [])):
            raise ValueError("This model uses external resources. Embed them in the GLB first.")

    def array(self, index):
        a = self.doc['accessors'][index]
        v = self.doc['bufferViews'][a['bufferView']]
        widths = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
        types = {5126: '<f4', 5125: '<u4', 5123: '<u2', 5121: 'u1'}
        width, dtype = widths[a['type']], np.dtype(types[a['componentType']])
        return np.ndarray((a['count'], width), dtype, buffer=self.bin,
                          offset=v.get('byteOffset', 0) + a.get('byteOffset', 0),
                          strides=(v.get('byteStride', width * dtype.itemsize), dtype.itemsize))

    def append(self, values, is_time=False):
        values = np.ascontiguousarray(values, dtype='<f4')
        if not np.isfinite(values).all():
            raise ValueError("The clip contains an invalid transform")
        views, accessors = self.doc['bufferViews'], self.doc['accessors']
        views.append(dict(buffer=0, byteOffset=len(self.bin), byteLength=values.nbytes))
        self.bin.extend(values.tobytes())
        a = dict(bufferView=len(views)-1, count=len(values), componentType=5126,
                 type={1: 'SCALAR', 3: 'VEC3', 4: 'VEC4'}[values.shape[1]])
        if is_time:
            a.update(min=[float(values.min())], max=[float(values.max())])
        accessors.append(a)
        return len(accessors)-1

    def prune_deleted_tracks(self):
        """Keep geometry, skins, morphs, images and selected clip data in a compact buffer."""
        # Unknown extensions can reference accessors or buffer views of their own.
        if any(not name.startswith('KHR_materials_') and name != 'KHR_texture_transform'
               for name in self.doc.get('extensionsUsed', [])):
            return
        acc_refs, view_refs = [], []
        for mesh in self.doc.get('meshes', []):
            for primitive in mesh['primitives']:
                if 'indices' in primitive:
                    acc_refs.append((primitive, 'indices'))
                for attrs in [primitive['attributes'], *primitive.get('targets', [])]:
                    acc_refs.extend((attrs, key) for key in attrs)
        acc_refs.extend((s, 'inverseBindMatrices') for s in self.doc.get('skins', []) if 'inverseBindMatrices' in s)
        for animation in self.doc.get('animations', []):
            for sampler in animation['samplers']:
                acc_refs.extend([(sampler, 'input'), (sampler, 'output')])
        view_refs.extend((img, 'bufferView') for img in self.doc.get('images', []) if 'bufferView' in img)

        def keep(key, refs):
            original = self.doc[key]
            used = sorted({ob[field] for ob, field in refs})
            remap = {old: new for new, old in enumerate(used)}
            for ob, field in refs:
                ob[field] = remap[ob[field]]
            self.doc[key] = [original[i] for i in used]

        keep('accessors', acc_refs)
        for accessor in self.doc['accessors']:
            if 'bufferView' in accessor:
                view_refs.append((accessor, 'bufferView'))
            for part in ('values', 'indices'):
                sparse = accessor.get('sparse', {}).get(part)
                if sparse:
                    view_refs.append((sparse, 'bufferView'))
        keep('bufferViews', view_refs)
        data = bytearray()
        for view in self.doc['bufferViews']:
            offset = view.get('byteOffset', 0)
            view['byteOffset'] = len(data)
            data.extend(self.bin[offset:offset+view['byteLength']])
            data.extend(bytes(-len(data) % 4))
        self.bin = data

    def write(self, path):
        self.doc['buffers'][0]['byteLength'] = len(self.bin)
        if Path(path).suffix.lower() == '.gltf':
            doc = dict(self.doc, buffers=[dict(byteLength=len(self.bin),
                uri='data:application/octet-stream;base64,' + base64.b64encode(self.bin).decode())])
            Path(path).write_text(json.dumps(doc, ensure_ascii=False), encoding='utf-8')
            return
        meta = json.dumps(self.doc, ensure_ascii=False, separators=(',', ':')).encode()
        meta += b' ' * (-len(meta) % 4)
        with Path(path).open('wb') as f:
            f.write(struct.pack('<4sIIII', b'glTF', 2, 28 + len(meta) + len(self.bin), len(meta), 0x4e4f534a))
            f.write(meta)
            f.write(struct.pack('<I4s', len(self.bin), b'BIN\0'))
            f.write(self.bin)
