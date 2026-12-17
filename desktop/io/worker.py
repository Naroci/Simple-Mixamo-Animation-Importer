"""Blender batch entry point. Requests and replies use UTF-8 JSON files."""
import json
import os
import sys
import tempfile
import traceback
from pathlib import Path

import numpy as np
import bpy
from bpy_extras.io_utils import axis_conversion

sys.path.insert(0, str(Path(__file__).resolve().parent))
from glb import Glb
from assets import attach
from retarget import Rig, binding, transfer


def load(path, scratch):
    path = Path(path)
    if path.suffix.lower() in ('.glb', '.gltf'):
        return Glb(path)
    if path.suffix.lower() != '.fbx':
        raise ValueError("Choose an FBX, glTF or GLB file")
    bpy.ops.wm.read_factory_settings(use_empty=True)
    if 'FINISHED' not in bpy.ops.wm.fbx_import(filepath=str(path)):
        raise ValueError("Blender could not open the FBX file")
    # Object slots outside the active take otherwise disappear when converting
    # an FBX with multiple clips and animated mesh objects back to glTF.
    if len(bpy.data.actions) > 1:
        for action in bpy.data.actions:
            for slot in action.slots:
                obj = bpy.context.scene.objects.get(slot.name_display)
                if not obj or slot.target_id_type != 'OBJECT' or obj.type == 'ARMATURE':
                    continue
                tracks = obj.animation_data_create().nla_tracks
                track = tracks.new()
                track.name = action.name
                strip = track.strips.new(action.name, int(action.frame_range[0]), action)
                strip.action_slot = slot
                track.mute = True
    scratch.unlink(missing_ok=True)
    # Blender's importer adopts the FBX scene rate. Keep the original action timing.
    bpy.ops.export_scene.gltf(filepath=str(scratch), export_animation_mode='ACTIONS',
                              export_anim_slide_to_zero=True, export_rest_position_armature=True)
    return Glb(scratch)


def add(req, scratch):
    src = load(req['source'], scratch)
    dst = Glb(req['base'])
    source, target = Rig(src.doc), Rig(dst.doc)
    signature = source.signature + target.signature
    mapping, issues = binding(source, target, req.get('profiles', {}).get(signature, {}))
    if issues:
        return dict(mappingRequired=True, issues=issues, signature=signature, mapping=mapping,
                    sourceBones={i: source.name(i) for i in source.joints},
                    targetBones={j: target.name(j) for j in target.joints})
    clips = src.doc.get('animations', [])
    if not clips:
        raise ValueError("The file has no animation takes")
    entries = dst.doc.setdefault('animations', [])
    added = []
    for index, animation in enumerate(clips):
        name = animation.get('name', '')
        if not name or name.lower() in ('mixamo.com', 'take 001') or name.endswith('|mixamo.com|Layer0'):
            name = Path(req['source']).stem
            if len(clips) > 1:
                name += f' {index+1}'
        clip = transfer(src, dst, source, target, mapping, animation)
        clip['name'] = name
        added.append(dict(index=len(entries), name=name))
        entries.append(clip)
    dst.write(req['output'])
    return dict(added=added, skipped=[source.name(i) for i in source.joints if i not in mapping])


class ExportReport:
    def report(self, kind, text):
        if 'ERROR' in kind:
            raise ValueError(text)
        print(text)


def write_fbx(doc, output, scratch):
    from io_scene_fbx import export_fbx_bin
    doc.write(scratch)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = 60
    bpy.ops.import_scene.gltf(filepath=str(scratch), import_pack_images=True, disable_bone_shape=True)
    # glTF creates one named NLA track per clip. The FBX writer uses strip names.
    groups = {}
    for obj in bpy.context.scene.objects:
        anim = obj.animation_data
        if not anim:
            continue
        anim.action = None
        for track in anim.nla_tracks:
            track.mute = False
            for strip in track.strips:
                strip.name = track.name
                groups.setdefault(track.name, []).append(strip)
    matrix = axis_conversion(to_forward='-Z', to_up='Y').to_4x4()
    # Blender normally emits one take per object strip. Sample all strips of a
    # clip together so a rigid receiver and the armature share one FBX stack.
    original = export_fbx_bin.fbx_animations_do
    def sample_group(scene_data, strip, start, end, *args, **kwargs):
        members = groups.get(strip.name, [strip])
        if strip != members[0]:
            return None
        for member in members:
            member.mute = False
        try:
            return original(scene_data, strip, min(m.frame_start for m in members),
                            max(m.frame_end for m in members), *args, **kwargs)
        finally:
            for member in members:
                member.mute = True

    try:
        if any(len(group) > 1 for group in groups.values()):
            export_fbx_bin.fbx_animations_do = sample_group
        result = export_fbx_bin.save(ExportReport(), bpy.context, filepath=str(output),
            global_matrix=matrix, axis_forward='-Z', axis_up='Y', apply_unit_scale=True,
            apply_scale_options='FBX_SCALE_UNITS', add_leaf_bones=False,
            bake_anim=bool(doc.doc.get('animations')), bake_anim_use_nla_strips=True,
            bake_anim_use_all_actions=False, bake_anim_simplify_factor=0.0,
            path_mode='COPY', embed_textures=True)
    finally:
        export_fbx_bin.fbx_animations_do = original
    if 'FINISHED' not in result:
        raise ValueError("FBX export failed")


def save(req, scratch):
    asset = Glb(req['base'])
    clips = asset.doc.get('animations', [])
    selected = []
    for item in req['clips']:
        selected.append(dict(clips[item['index']], name=item['name']))
    if selected:
        asset.doc['animations'] = selected
    else:
        asset.doc.pop('animations', None)
    if len(selected) != len(clips):
        asset.prune_deleted_tracks()
    path = Path(req['output'])
    names = sorted(a['name'] for a in selected)
    with tempfile.TemporaryDirectory(dir=path.parent, prefix='.simpleanim-') as folder:
        candidate = Path(folder) / path.name
        if path.suffix.lower() == '.fbx':
            write_fbx(asset, candidate, scratch)
        elif path.suffix.lower() in ('.glb', '.gltf'):
            asset.write(candidate)
        else:
            raise ValueError("Choose an FBX, glTF or GLB destination")
        check = load(candidate, scratch)
        if sorted(a.get('name', '') for a in check.doc.get('animations', [])) != names:
            raise ValueError("Reopening the export returned different clip names")
        if not check.doc.get('skins') or len(check.doc.get('meshes', [])) != len(asset.doc['meshes']):
            raise ValueError("Reopening the export returned an incomplete character")
        if asset.doc.get('images') and not check.doc.get('images'):
            raise ValueError("Reopening the export returned a character without its textures")
        def durations(glb):
            spans = {}
            for animation in glb.doc.get('animations', []):
                times = [glb.array(s['input']) for s in animation['samplers']]
                spans[animation['name']] = max(t[-1, 0] for t in times) - min(t[0, 0] for t in times)
            return spans
        expected, actual = durations(asset), durations(check)
        if any(abs(duration - actual[name]) > 1/30 + 0.001 for name, duration in expected.items()):
            raise ValueError("Reopening the export changed a clip's duration")
        os.replace(candidate, path)
    return {}


def append_tracks(asset, req):
    channels, samplers = [], []
    offset = 0
    samples = np.fromfile(req['samples'], dtype='<f4')
    for track in req['tracks']:
        node = asset.doc['nodes'][track['node']]
        if 'matrix' in node:
            from retarget import trs
            position, rotation, scale = trs(node).decompose()
            node.pop('matrix')
            node.update(translation=list(position), rotation=[rotation.x,rotation.y,rotation.z,rotation.w],
                        scale=list(scale))
        count = track['keys']
        path, mode = track['path'], track['interpolation']
        width = 4 if path == 'rotation' else 3
        end = offset + count
        times = samples[offset:end].reshape(count, 1)
        input_index = asset.append(times, is_time=True)
        size = count * width * (3 if mode == 'CUBICSPLINE' else 1)
        values = samples[end:end+size].reshape(-1, width)
        output_index = asset.append(values)
        channels.append(dict(sampler=len(samplers), target=dict(node=track['node'], path=path)))
        samplers.append(dict(input=input_index, output=output_index, interpolation=mode))
        offset = end + size
    if offset != len(samples) or not channels:
        raise ValueError("Incomplete combined animation")
    asset.doc.setdefault('animations', []).append(dict(name=req['name'], channels=channels, samplers=samplers))


def execute(req, scratch):
    if req['operation'] in ('open', 'motion'):
        asset = load(req['source'], scratch)
        if req['operation'] == 'open' and not any('mesh' in n and 'skin' in n for n in asset.doc.get('nodes', [])):
            raise ValueError("Open a skinned character first. Use Add Animations for motion-only files.")
        asset.write(req['output'])
        return {}
    if req['operation'] == 'add':
        return add(req, scratch)
    if req['operation'] == 'combine':
        asset = Glb(req['base'])
        for clip in req.get('clips', [req]):
            append_tracks(asset, clip)
        asset.write(req['output'])
        return {}
    if req['operation'] == 'attach':
        asset = Glb(req['base'])
        attach(asset, load(req['source'], scratch))
        asset.write(req['output'])
        return {}
    if req['operation'] == 'save':
        return save(req, scratch)
    raise ValueError("Unknown operation")


if __name__ == '__main__':
    request, reply = map(Path, sys.argv[sys.argv.index('--')+1:])
    try:
        with tempfile.TemporaryDirectory() as folder:
            result = execute(json.loads(request.read_text()), Path(folder) / 'converted.glb')
    except Exception as exc:
        traceback.print_exc()
        result = dict(error=str(exc) or type(exc).__name__)
    reply.write_text(json.dumps(result), encoding='utf-8')
