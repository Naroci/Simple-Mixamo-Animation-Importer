# SimpleAnimImport

Open a skinned Mixamo character, preview its existing clips and add animations from other FBX or GLB files. The character keeps its mesh, skeleton and skin weights. Motion-only downloads and downloads with their own character can both supply clips.

![Textured character preview with Walk selected](docs/viewer.png)

## Build and run

Use CMake 3.21+, a C++20 compiler, Qt 6 Widgets, OpenGL and OpenGLWidgets, and a desktop OpenGL 3.3 core context. The batch importer and FBX writer use **Blender 5.0.1** with its bundled Python, NumPy, glTF and FBX modules. Set `SIMPLEANIM_BLENDER` to the executable if Blender is outside your PATH. Qt Test is used when building tests.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/SimpleAnimImport
```

Pass a model filename to open it at launch. Keep the adjacent `io/` directory with the executable. A local install is also available with `cmake --install build --prefix /your/install/path`.

## Add and manage clips

1. Choose **Open Model** and select a skinned FBX or self-contained GLB. The clip list shows the animations already in the file.
2. Choose **Add Animations** for one or more files, or drop files or a whole folder into the open model. Folder imports include FBX and GLB files in subfolders. Review the proposed names and uncheck any takes you want to skip. Generic Mixamo take names default to the source filename.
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

To register this test with CTest, set `SIMPLEANIM_TEST_MODEL` and `SIMPLEANIM_TEST_CLIP` to the sample paths when configuring CMake. The combination test always checks curve timing, layer priority and visible-surface picking. Set `SIMPLEANIM_TEST_COMBINATION` to a multi-clip Mixamo GLB to exercise selection, clip creation, save, undo and reopening through the UI. The full UI test uses a humanoid with a right hand, finger bones and at least three skeletal clips. Run `ctest --test-dir build --output-on-failure` in a graphical desktop session.

The batch regression uses the supplied TalesOfTeha character directory, the Female Basic Locomotion Pack and a temporary output directory.

```sh
blender -b --factory-startup --disable-autoexec --python-exit-code 1 \
  --python tests/roundtrip.py -- "/path/to/Models/Character" \
  "/path/to/Female Basic Locomotion Pack" /tmp/simpleanim-roundtrip
```

For a Godot engine check, copy Bot.glb, Bot.fbx, Elf.glb and Dwarf.glb from the test output and `tests/engines/check_godot.gd` into an empty Godot project. Run `godot --headless --import` and then `godot --headless --script res://check_godot.gd` from that project. The script samples the imported animations and checks foot movement.

For the Unity Editor check, copy Bot.fbx into a disposable project's Assets folder and `tests/engines/VerifyCharacter.cs` into Assets/Editor. Run the editor with `-batchmode -nographics -projectPath /path/to/project -executeMethod VerifyCharacter.Run -logFile -`. The check samples Walk and Run on the imported Generic rig. Local verification covered Blender 5.0.1 and Godot 4.7.2. The Unity Editor check requires an installed editor.
