"""Pack local glTF resources and append rigid attachments without reindexing the rig."""
import base64
import json
import mimetypes
from pathlib import Path
from urllib.parse import unquote, unquote_to_bytes, urlsplit


def resource(folder, uri):
    if uri.startswith('data:'):
        header, body = uri.split(',', 1)
        data = base64.b64decode(body) if header.endswith(';base64') else unquote_to_bytes(body)
        return data, header[5:].split(';')[0]
    location = urlsplit(uri)
    path = (folder / unquote(location.path)).resolve()
    if location.scheme or location.netloc or not path.is_relative_to(folder):
        raise ValueError('External glTF resources must be inside the model folder')
    return path.read_bytes(), mimetypes.guess_type(path.name)[0]


def pack(path):
    folder = path.resolve().parent
    doc = json.loads(path.read_bytes())
    data = bytearray()

    def append(block):
        offset = len(data)
        data.extend(block)
        data.extend(bytes(-len(data) % 4))
        return offset

    offsets = []
    for buf in doc['buffers']:
        block, _ = resource(folder, buf['uri'])
        if len(block) < buf['byteLength']:
            raise ValueError('Incomplete glTF buffer')
        offsets.append(append(block))
    views = doc.setdefault('bufferViews', [])
    for view in views:
        view.update(byteOffset=view.get('byteOffset', 0) + offsets[view['buffer']], buffer=0)
    for image in doc.get('images', []):
        if 'uri' in image:
            block, mime = resource(folder, image.pop('uri'))
            image.update(bufferView=len(views), mimeType=image.get('mimeType') or mime)
            views.append(dict(buffer=0, byteOffset=append(block), byteLength=len(block)))
    doc['buffers'] = [dict(byteLength=len(data))]
    return doc, data


def attach(asset, other):
    dst, src = asset.doc, other.doc
    if src.get('skins') or not src.get('meshes'):
        raise ValueError('Choose an attachment with rigid mesh parts')
    keys = ('nodes', 'meshes', 'materials', 'textures', 'samplers', 'images', 'accessors', 'bufferViews')
    offsets = {key: len(dst.get(key, [])) for key in keys}

    def shift(obj, field, key):
        if field in obj:
            obj[field] += offsets[key]

    for view in src['bufferViews']:
        view['byteOffset'] = view.get('byteOffset', 0) + len(asset.bin)
    for item in src['accessors'] + src.get('images', []):
        shift(item, 'bufferView', 'bufferViews')
        if 'sparse' in item:
            raise ValueError('Sparse attachments are unsupported')
    for texture in src.get('textures', []):
        shift(texture, 'source', 'images')
        shift(texture, 'sampler', 'samplers')

    def textures(obj):
        for name, value in obj.items():
            if isinstance(value, dict):
                if name.endswith('Texture'):
                    shift(value, 'index', 'textures')
                textures(value)

    for material in src.get('materials', []):
        textures(material)
    for mesh in src['meshes']:
        for primitive in mesh['primitives']:
            shift(primitive, 'material', 'materials')
            shift(primitive, 'indices', 'accessors')
            for attrs in [primitive['attributes'], *primitive.get('targets', [])]:
                for name in attrs:
                    shift(attrs, name, 'accessors')
    for node in src['nodes']:
        node.pop('camera', None)
        shift(node, 'mesh', 'meshes')
        if 'children' in node:
            node['children'] = [i + offsets['nodes'] for i in node['children']]
    for key in ('extensionsUsed', 'extensionsRequired'):
        if src.get(key):
            dst[key] = sorted(set(dst.get(key, []) + src[key]))
    for key in keys:
        if src.get(key):
            dst.setdefault(key, []).extend(src[key])
    roots = src['scenes'][src.get('scene', 0)]['nodes']
    dst['scenes'][dst.get('scene', 0)].setdefault('nodes', []).extend(i + offsets['nodes'] for i in roots)
    asset.bin.extend(other.bin)
