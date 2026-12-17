# SimpleAnimImport

Open a skinned Mixamo character, preview its existing clips and add animations from other FBX, GLB or glTF files. The character keeps its mesh, skeleton and skin weights. Motion-only downloads and downloads with their own character can both supply clips.

![Textured character preview with Walk selected](docs/viewer.png)

## Build and run

Use CMake 3.21+, a C++20 compiler, Qt 6 Widgets, OpenGL and OpenGLWidgets, and a desktop OpenGL 3.3 core context. The batch importer and FBX writer use **Blender 5.0.1** with its bundled Python, NumPy, glTF and FBX modules. Set `SIMPLEANIM_BLENDER` to the executable if Blender is outside your PATH. Qt Test is used when building tests.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/SimpleAnimImport
```

Pass a model filename to open it at launch. Keep the adjacent `io/` directory with the executable. A local install is also available with `cmake --install build --prefix /your/install/path`.

## One window, four workspaces

The toolbar contains recent models, file operations, undo, redo, the current file and the view switch. An asterisk marks unsaved changes. On narrow windows, hover over the icons for their labels. The file picker remembers folders and lists local places and mounted devices.

Open **Workspace** next to **Single** and **Quad View**. Choose **Clips**, **Animation Editor**, **Transfer Motion** or **In Place**. The toolbar shows the current workspace and the menu marks it with a check. You can also use the arrow keys to move between tiles, Enter to select and Esc to close the menu.

You can switch workspaces before loading a model. [Preview the empty Animation Editor](docs/empty-editor.png). Choose **Open Model**, use **Recent Models** or drop a model into the window to start working in the selected workspace. Editing tools become available when their input is ready. In **Transfer Motion**, the first model is the target. Use **Source…** or drop a second file to load the motion. In **In Place**, use **Add Animations** if the model has no clips.

Create a clip to add it to the library, then save or export from **Clips**. Cancelling a draft leaves the library unchanged.

![The Workspace menu with Clips selected](docs/workspace-menu.png)

Choose **Quad View** or press Ctrl+Alt+Q for Top, Perspective, Front and Right. The three orthographic cameras use world axes. Panning and zooming in one of them updates the other two. All four panes share the pose and selection. The viewer, clip combination, pose editor and In Place support Quad View. Transfer Motion has a dedicated source and target pair.

![Four projections in the main window](docs/quad-view.png)

## Keep a walk, run or jump in place

1. Select a clip, then choose **In Place**. The automatic motion source prefers the hips. Use the dropdown to choose a different joint or the armature.
2. **Lock position** holds the selected world coordinates at their first-frame values. The default X and Z locks retain vertical movement, including a jump. Enable **Y · Height** to hold the height too. **Remove travel** subtracts the linear displacement from start to end while preserving sway and other movement within the cycle.
3. Scrub or play. Hold **Hold to compare** to see the original with the camera fixed. Enter a name and choose **Create Clip**. The copy stores the corrected translation in the animation data, so it also plays in place after export.

![World axis choices with the original clip available for comparison](docs/in-place.png)

## Author and correct animation

- **Animation Editor** opens the selected clip as a copy or starts a blank animation on a character without clips. **New Animation** in the library also offers a rest pose, the current frame, a clip copy or a correction layer.
- Pick bones or click on the mesh. Box and lasso support Shift to add and Ctrl to subtract. Press F to frame the selection. Orbit with Alt-drag or middle-drag. Shift-middle-drag pans.
- Choose Move (G), Rotate (R) or Scale (S) and drag a handle. Use X, Y or Z during a drag to constrain the axis and Esc to cancel. Moving a wrist or ankle can solve the two parent joints. **Bend** sets the pole angle for the next move. **Direct offset** translates the bone itself.
- Choose **Add Track** or the plus symbol on a parent row. Select Position, Rotation or Scale to edit that property in the inspector or the timeline footer. Press I to insert a key, or enable **Auto Key**. When using IK, select the bone row to key all pending changes together.
- Double-click a child track to insert a key. Drag a parent diamond to move its keys together. Shift-click to select several keys. Use Ctrl+C, Ctrl+V, Ctrl+D and Delete for key editing. The interpolation menu offers linear and stepped playback. **Match First Pose** keys the initial pose at the end.
- **New Animation → Correct selected clip** keeps the source running under sparse offset keys. The first correction sets neutral boundaries at the start and end. Add neutral keys around a shorter correction interval as needed. Only affected channels are resampled. **Create Clip** publishes a separate copy.

![Property tracks and pose controls in all four projections](docs/animation-editor.png)

## Transfer motion across skeletons

1. Open the target, then choose **Transfer Motion** and open or drop a source with clips. **Add Parts** includes rigid meshes from a separate file. Use **Set reference pose** for source and target times, an external reference, motion scale, shoulder travel or per-node offsets.
2. Select a profile and run **Auto Match**. Review the source and target together. Select a row or click a source bone, then pick a target bone or rigid mesh. The target list is searchable. Manual assignments lock automatically. Set a row to **Skip** to free a receiver. Extra target bones follow their parents. World-space evaluation includes intermediate source joints.
3. **Live Preview** reevaluates the target at the current source time. Hold **Show original** for comparison. A reach warning jumps to the peak residual of its interval. Save the mapping as JSON for reuse with the same rigs and parts. Inspect contact and finger placement before creating clips, especially after a hand swap.
4. **Review Clips** lets you select and rename takes. **Create Clips** adds them together. Undo also removes parts added by that transfer. The output uses local curves on the target skeleton and rigid nodes. It does not require the source skeleton at runtime.

### First-person example

From the supplied weapon directory, open `first_person_armsglb/scene.gltf` and choose `usp/usp_test.glb` as the motion source. **P8 + reference** appears when the companion files are available. It takes geometry from `p8/P8_Base_Weapon_w.glb` and calibration from `tests/Arns_PreEdited_1.glb`. The reference pairs `Idle_Unsil` with the first frame of `Shoot_1`. The hand swap and mirrored motion are specific to these assets. Check the grip, confirm both hand roles and review the four preselected clips. The hold is static. Use `Shoot.1_Unsil` to check the slide and `Reload_Unsil` to check the magazine.

![Paired source and target previews with the calibrated grip](docs/transfer-motion.png)

The arm screenshots show a posed adaptation of [First Person arms](https://sketchfab.com/3d-models/first-person-arms-e3c42c05b22944e5839deb8e003f0987) by [DJMaesen](https://sketchfab.com/bumstrum), licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

## Add and manage clips

1. Choose **Open Model** and select a skinned FBX, self-contained GLB or glTF. External glTF buffers and textures must be inside the model folder. Saving glTF embeds these resources in the file. The clip list shows the animations already in the file.
2. Choose **Add Animations** for one or more files, or drop files or a whole folder into the open model. Folder imports include FBX, GLB and glTF files in subfolders. Review the proposed names and uncheck any takes you want to skip. Generic Mixamo take names default to the source filename.
3. Click a clip to play it. Drag the playhead, step between frames, adjust playback speed or toggle **Loop**. Orbit by dragging, pan with Shift-drag and zoom with the wheel. **F** frames the current pose. The skeleton button overlays the bones. The camera follows horizontal hip motion during playback.
4. Use the search box, **Rename** or **Delete** to manage clips. Ctrl-click or Shift-click for multiple selections. Ctrl+Z and Redo apply to import, rename and delete. Both history actions are in the clip list's context menu.
5. **Save** updates the opened model in its original format. **Export** writes a separate character with all or selected clips. Use the FBX profile for Unity or binary glTF for Godot. Each output is written to a temporary file and reopened to check clip names, durations and character data before replacing the destination.

## Combine clips

1. Select a base clip, such as a walk, then choose **Combine Clips**. The base sets the duration and supplies the movement of all unselected bones.
2. Choose **Add Motion** and pick a second clip, such as a wave. With its row selected, draw around the waving arm on the character. The preview now shows the walk with that arm's movement. Each added clip plays one cycle over the duration of the base.
3. Choose **Mesh** to select on the visible surface, or **Bones** to work directly on the skeleton. Both views edit the same selection. On the mesh, each covered surface point selects its strongest bone influence. The gold overlay and cyan outline show the area influenced by the selected bones.
4. Drag a **Box** or draw a freehand **Lasso** to replace the active row's selection. Hold Shift to add or Ctrl to subtract. The single-bone tool toggles a bone with a click. **Include child bones** extends subsequent selections down the skeleton. Playback pauses while you draw. Esc cancels the gesture. Middle-drag or Alt-drag orbits the model so you can reach the other side.
5. Repeat **Add Motion** for more clips. Each row has its own selection. Drag rows to change priority. If two rows select the same bone, the lower row supplies its motion. Use the × on a row to remove it.
6. Enter a **Clip name** and choose **Create Clip**. The new clip appears in the library alongside its sources. You can preview, rename, delete, undo, save and export it like an imported clip.

![A walk combined with three motion layers, with a freehand selection around the forearm](docs/combine-clips.png)

## Skeleton matching and format support

The importer resolves Mixamo namespaces, checks joint ancestry, aligns the source and target rest-pose axes and scales translations using leg length. Optional unmapped bones are listed during import. Ambiguous or missing primary joints open **Match Skeleton**. Accepted mappings are reused for that source and target rig pair.

The viewer supports triangle meshes, embedded base-color textures, four joint influences per vertex, and step, linear and cubic skeletal animation. The workflow targets humanoid skeletal clips. Facial morph playback, compressed geometry extensions and arbitrary character rigs fall outside the tested workflow. FBX saves rebuild the character and its animation takes through Blender. Empty FBX takes without animation curves are omitted on import.

## Verification

The desktop flow test opens a temporary copy, drops a clip onto the window, renames and previews it, exports the selection, saves, deletes, undoes and reopens the character. Run it in a graphical desktop session.

```sh
./build/viewer_flow /path/to/WElf_Female_Default.glb /path/to/walking.fbx
```

Set `SIMPLEANIM_TEST_MODEL` and `SIMPLEANIM_TEST_CLIP` to the sample paths when configuring CMake to register the viewer and workspace tests with CTest. The workspace test checks navigation before loading a model, the file picker, recent models, drag and drop, and adding the first clip in **In Place**.

The combination test always checks curve timing, layer priority and visible-surface picking. Set `SIMPLEANIM_TEST_COMBINATION` to a multi-clip Mixamo GLB to exercise selection, clip creation, save, undo and reopening through the UI. The full UI test uses a humanoid with a right hand, finger bones and at least three skeletal clips. Run `ctest --test-dir build --output-on-failure` in a graphical desktop session.

The batch regression uses the supplied TalesOfTeha character directory, the Female Basic Locomotion Pack and a temporary output directory.

```sh
blender -b --factory-startup --disable-autoexec --python-exit-code 1 \
  --python tests/roundtrip.py -- "/path/to/Models/Character" \
  "/path/to/Female Basic Locomotion Pack" /tmp/simpleanim-roundtrip
```

For a Godot engine check, copy Bot.glb, Bot.fbx, Elf.glb and Dwarf.glb from the test output and `tests/engines/check_godot.gd` into an empty Godot project. Run `godot --headless --import` and then `godot --headless --script res://check_godot.gd` from that project. The script samples the imported animations and checks foot movement.

For the Unity Editor check, copy Bot.fbx into a disposable project's Assets folder and `tests/engines/VerifyCharacter.cs` into Assets/Editor. Run the editor with `-batchmode -nographics -projectPath /path/to/project -executeMethod VerifyCharacter.Run -logFile -`. The check samples Walk and Run on the imported Generic rig. Local verification covered Blender 5.0.1 and Godot 4.7.2. The Unity Editor check requires an installed editor.

Set `SIMPLEANIM_TEST_WEAPONS` to the local weapon directory to register the integrated editor and transfer test. The standalone `motion_math` test covers unequal joint counts, correction layers and in-place motion under a rotated and scaled parent. The viewer test also reopens an exported in-place clip and samples its hip position and height.

For the first-person engine check, export the four default clips as `rig.glb` and `export.fbx`. Put both files and `tests/engines/check_transfer.gd` into an empty Godot project. Run `godot --headless --import`, then `godot --headless --script res://check_transfer.gd`. The script samples wrist motion and measures the slide and magazine relative to the body. Godot converts the period in `Shoot.1_Unsil` to an underscore on import.
