"""Run with blender -b --factory-startup --python-exit-code 1 --python tests/roundtrip.py -- ASSET_ROOT PACK OUTPUT."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'desktop/io'))
from worker import execute, Glb

root, pack, out = map(Path, sys.argv[sys.argv.index('--')+1:])
out.mkdir(parents=True, exist_ok=True)
def run(op, **kw):
    return execute(dict(operation=op, **kw), out/'scratch.glb')

def save(base, path, names):
    run('save', base=base, output=path, clips=[dict(index=i, name=n) for i, n in enumerate(names)])

def names(path):
    return [a['name'] for a in Glb(path).doc.get('animations', [])]

elf = root/'GLB/WElf_Female_Default.glb'
base = out/'elf-original.glb'
run('open', source=elf, output=base)
original = names(base)
assert len(original) == 12
added = out/'elf-walk.glb'
run('add', source=pack/'walking.fbx', base=base, output=added)
save(added, out/'Elf.glb', original+['Walk'])
assert names(out/'Elf.glb') == original+['Walk']
assert Glb(elf).doc['skins']==Glb(out/'Elf.glb').doc['skins']
assert Glb(elf).doc['materials']==Glb(out/'Elf.glb').doc['materials']
save(out/'Elf.glb', out/'Elf-pruned.glb', original)
assert names(out/'Elf-pruned.glb') == original

dwarf=root/'Mixamo/Download/dwarfFix.glb'
report=run('add', source=pack/'jump.fbx', base=dwarf, output=out/'Dwarf.glb')
assert report['skipped'] and len(Glb(out/'Dwarf.glb').doc['skins'][0]['joints'])==41
rig = root/'Mixamo/Action Adventure Pack/Y Bot.fbx'
bot=out/'bot.glb'
run('open', source=rig, output=bot)
walk=out/'bot-walk.glb'
run('add', source=pack/'walking.fbx', base=bot, output=walk)
run('add', source=root/'Mixamo/Download/runforward.fbx', base=walk, output=out/'bot-run.glb')
clips=names(bot)+['Walk','Run']
assert len(names(out/'bot-run.glb'))==len(clips)
for ext in ('glb','fbx'):
    path=out/f'Bot.{ext}'
    save(out/'bot-run.glb', path, clips)
    checked=out/f'reopened-{ext}.glb'
    run('open', source=path, output=checked)
    asset=Glb(checked)
    assert set(names(checked))==set(clips)
    assert len(asset.doc['meshes'])==2
    for anim in asset.doc['animations']:
        if anim['name'] in ('Walk','Run'):
            assert any(np.ptp(asset.array(s['output']),axis=0).max()>0.1 for s in anim['samplers'])
    save(out/'bot-run.glb',out/f'Empty.{ext}',[])
print("PASS: elf 12 -> 13 -> 12, dwarf 41 joints, skinned source, GLB/FBX round trips and empty clip library")
