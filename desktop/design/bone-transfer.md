# Transfer motion between rigs

The two views show actual reference geometry. The source is Idle_Unsil at zero. The target combines the original arm mesh and P8 parts aligned to a prepared grip. This clip holds one pose for 1.25 seconds. Both keys of all 135 source channels have identical values.

![Transfer Motion review with source and target hands marked](bone-transfer-konzept.png)

## Live preview

Enable **Live Preview** by default. Every change to a role, axis, hand swap or reference offset re-evaluates the target at the current source time. Update its joints, skin and rigid parts together, even while paused. Keep the playhead and cameras stable. The active pair is cyan. **Bones** toggles the overlay. Hold **Show original** to compare the unmodified target at the same camera angle. Release to return to the draft.

When a mapping is incomplete, keep evaluating independent chains, restore unresolved branches to their reference pose and highlight the missing anchor. Invalidate previous asynchronous results when the draft changes. **Create Clips** bakes the same evaluation that drives preview. **Cancel** drops the draft.

![Synchronized Shoot.1_Unsil sample with mapped arm motion and the P8](bone-transfer-preview.gif)

The animation is an offline feasibility sample at 24 fps, with a short hold before replay. It uses a manually confirmed grip-side swap, the prepared P8 calibration, mirrored wrist deltas, a two-segment arm solve with shoulder compensation and separate slide and trigger transforms. Fingers retain the calibrated grip. This example demonstrates paired motion. The interactive dialog, general matching and individual finger transfer remain proposed work.

## User flow

1. Open the target arms. Choose **Transfer Motion** and drop in a source with clips. Add the P8 as a set of movable parts. Select **First-person arms** or let the app propose that profile. The same dialog can use **Full body** for Mixamo and **Custom** for other skeletons.
2. Choose **Set reference pose**. Pair a source hold pose with a target frame, or align the target by hand. For this example, take Idle_Unsil at zero and Shoot_1 at zero from the prepared P8. The reference file only supplies calibration. The selected arms and P8 supply the output geometry.
3. **Auto Match** proposes roles. Select a row to light up both sides. Click a source bone, then its target bone or rigid mesh, or use the searchable dropdown. Confirm the two hand roles together and preview the mirrored and original directions. Lock manual matches when rerunning automatic matching. Keep optional omissions visible.
4. Scrub both previews together. Highlight intervals with reach, contact, missing track or axis problems. Click an interval to jump to its largest error. Fix a constant mismatch once in the reference pose, or open **Edit as Copy** for a short keyed correction. Keep fixes per rig pair, per attachment or per clip as appropriate.
5. Select clips, review names, then **Create Clips**. Save the mapping and calibration for future imports. Start with Idle_Unsil, Shoot.1_Unsil, Draw_Unsil and Reload_Unsil, in that order. Exclude suppressor-specific actions from the default selection for this target.

## Inspected assets

Paths below are relative to the local fpa/mdl/weapon directory.

| Asset | Observed structure | Use |
| --- | --- | --- |
| first_person_armsglb/scene.gltf | 50 skin joints, one mesh, no clips, external scene.bin and textures | Target arm skin |
| p8/P8_Base_Weapon_w.glb | Eight separate meshes, no skin or animation | Target rigid parts |
| usp/usp_test.glb | 45 skin joints, three meshes, 16 clips | Source arm and part motion |
| usp/world_usp.glb | One mesh, no skin or clips | Static display only |
| tests/Arns_PreEdited_1.glb | 50 skin joints, eight animated part controls outside the skin, Shoot_1 lasting 0.417 s | Grip and part alignment reference |

The prepared file and the original arms match by name and parent for all 50 joints. The maximum distance between corresponding bind origins, reconstructed from inverse bind matrices, is below 0.00002 model units. Their default node transforms differ. Applying the reference joint transforms to the original arm skin reproduced the reference bounding box within 0.00003 units per coordinate. Aligning the P8 by the Body bounds, a uniform scale and a 180-degree Y rotation matched seven of eight part bounding boxes at the reference frame within 0.001 units. Check Trigger separately. Matching bounds do not prove identical geometry or contact.

The existing fpa/Scenes/Weapons/P8/Models/ViewModel/P8_ViewModel.tscn uses the prepared file. Its Shoot_1, Shoot_2 and Shoot_3 resources contain tracks. Draw, Idle and Reload there are empty resources. Preserve its part paths if replacing a scene dependency, especially Armature/Body2, Slider and Trigger2. Prefer a separate export and test in a copy of the scene.

## Mapping rules

| Source | Proposed target | Basis and handling |
| --- | --- | --- |
| Bone_Lefthand | R_wrist_027 | Grip role in the reference poses. Confirm the side swap. |
| Bone_Righthand | L_wrist_04 | Support role. Drive the wrist relative to the body or moving part as contact changes. |
| Bone02 | Body | Grip frame and main rigid part. Keep Bone03 as an intermediate transform when evaluating its children. |
| Bone54 | Schlitten | Dominant joint for 231 of 314 vertices in the slide material. Transfer motion along the target guide using calibrated travel. |
| Bone58 | Magazine | Independent travel during Reload_Unsil. Keep a separate motion track. |
| Bone25 | Trigger | Rotates in Shoot.1_Unsil. Check the pivot and angular range against the prepared Trigger control. |
| Bone56 | Skip | Its weighted geometry is the suppressor. |
| Other parts | Hold relative to Body | Only add independent movement after verifying a suitable axis and track. |

Use names, hierarchy, bind-space directions, skin influence, movement and contact as separate evidence. Bone04 and Bone 04 are distinct source nodes. Use stable paths and indices internally. Collisions after normalization require review. Give explicit mappings priority. Never silently assign two independent tracks to one receiver.

- **Extra target bones** keep reference local transforms and follow parents. Optionally distribute twist along a confirmed chain. The target has palm joints and fourth finger joints. Map finger groups by thumb position, fan order, joint direction and bend. Confirm ambiguous fingers together in a close-up.
- **Missing intermediate target bones** require evaluating the entire source chain and reconstructing local transforms relative to the nearest mapped target ancestor. If an optional branch is absent, skip that branch and list affected tracks. Missing essential anchors block only the affected transfer.
- **Shorter source arms** need wrist and elbow goals. Solve the target upper arm and forearm from a wrist target and an elbow direction, keeping lengths fixed. Use the previous bend plane when the arm straightens. Allow shoulder adjustment within a calibrated range or show the residual error.
- **Rigid parts** can follow copied USP driver nodes with a constant reference offset, preserving the USP hierarchy where needed. The driver root must have one owner. In the default bake, evaluate the source, derive body motion once, then place the grip wrist from its target body offset. Bake ordinary local curves for the target arms and rigid part nodes. Keep drivers when requested. Avoid applying hand movement twice.

## Numerical probe

Sample each clip at 121 evenly spaced times including both endpoints. Evaluate source world transforms and measure wrist and part displacement relative to Bone02. For a deliberately simple reach test, start the target at the prepared grip, swap hand roles, reflect X and apply source wrist displacements from Idle_Unsil scaled by the ratio of slide lengths (about 3.0313). Compare shoulder-to-goal distance with the two target arm segments at the reference frame. Count samples beyond 100.1% of that reach. These are diagnostics for an initial approximation, not error rates for a finished solver.

| Clip | Grip overreach | Support overreach | Peak support reach | Peak Bone58 displacement in source units |
| --- | ---: | ---: | ---: | ---: |
| Shoot.1_Unsil | 39/121 | 48/121 | 101.5% | <0.00001 |
| Draw_Unsil | 29/121 | 67/121 | 133.8% | <0.00001 |
| Reload_Unsil | 10/121 | 26/121 | 112.7% | 10.171 |

Bone_Lefthand stayed within 0.000004 source units of its relative reference position across all three probes. Treat the hand as attached during those intervals. Re-evaluate contact for each new clip. For mirrored motion conjugate rotation deltas by the reflection matrix, then convert to proper local rotations. Reflect displacement vectors separately. Compare against the reference pose before applying to all clips.

## Implementation order

1. Extend the existing importer to bundle external glTF buffers and textures and accept static part assets as attachments. Preserve node identities across scene merging. Add reference-pose inspection and the editor's pose controls.
2. Extend Match Skeleton and desktop/io/retarget.py with profile-specific anchors. The current full-body requirements and leg-length scaling cannot operate on these arm rigs. Persist mappings by joint paths, bind transforms, part identity and calibration. Validate before reuse.
3. Evaluate source motion in reference space, solve target contacts, convert back to parent-local tracks and preview through Scene. Bake keys at source times and refine between keys where errors exceed tolerance. Keep separate tracks for the moving parts, including nodes outside the skin.
4. Reopen exported GLB and FBX independently. Check grip drift, finger orientation, reach, magazine release and return, part pivots and loop seams. Verify track paths and movement in Godot, including motion on non-skin nodes. These are planned acceptance tests.

The profile and bone-map workflow follows [Godot retargeting](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/retargeting_3d_skeletons.html). Bind-space evaluation follows [Khronos glTF skinning](https://github.khronos.org/glTF-Tutorials/gltfTutorial/gltfTutorial_020_Skins.html).

The illustration uses a posed rendering of [First Person arms](https://sketchfab.com/3d-models/first-person-arms-e3c42c05b22944e5839deb8e003f0987) by [DJMaesen](https://sketchfab.com/bumstrum), licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
