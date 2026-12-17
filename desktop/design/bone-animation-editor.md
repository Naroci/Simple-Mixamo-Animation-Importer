# Bone animation editor

This design uses the existing viewport, clip library and transport. The mockup shows a proposed editor with illustrative keys, rendered using the P8, the original arm mesh and a reference pose from frame zero of Shoot_1 in Arns_PreEdited_1.glb.

![Editing the right wrist with a rotation gizmo and a timeline](bone-animation-editor-konzept.png)

## Make a clip

1. Choose **New Animation** in the library. Start with the rest pose, the current frame or a copy of a clip. A rig with no clips can start from rest. **Edit as Copy** on any imported, combined or transferred clip goes straight to the third option.
2. Set a name, length and frame rate. For a new clip, capture the starting pose at frame zero. The first key for a changed channel also records its starting value at zero. Creating a clip from a posed frame must capture every difference from rest.
3. Click a bone or its mesh surface. The inspector and timeline follow the selection. Use Shift to extend it, Box or Lasso for a region and the bone name search for hidden joints. **F** frames the selection. Middle-drag or Alt-drag orbits, Shift-middle-drag pans, and the wheel zooms.
4. Move the playhead, pose the model and press **I** or **Insert Key**. With a property selected, this sets a key for that track. With the bone selected, it records changed channels for that pose, including joints moved by a solver. **Auto Key** is initially off. When enabled it commits on release. With it off, keep a visible pending pose and offer Key, Discard or Stay before leaving that frame.
5. Drag, duplicate, copy, paste or delete timeline diamonds. Expand a bone to see position, rotation and scale separately. Preview in a loop. **Match First Pose** copies the start pose to the end explicitly. **Create Clip** commits a new library item in one undoable operation.

For a one-second loop at 30 fps, keep the starting hand pose at 0, turn the wrist at 12, ease back at 24 and copy the starting pose to 30. The final key is at 1.00 s. The loop plays the half-open interval from 0 up to 1.00 s.

## Property tracks

![Selecting wrist rotation, inserting a key at frame 12 and dragging it to frame 15](property-tracks.gif)

Each bone or object owns a collapsible row. **Add Track** picks a bone or object and its first property. The **+** on an existing row lists Position, Rotation and Scale. Selecting an existing property reveals and focuses it. For example, the wrist can show all three properties while Schlitten needs only Position.

- Click a property name to select the corresponding viewport object and tool. The timeline footer shows its editable X, Y and Z values at the playhead. The inspector highlights the same property. Each property has its own interpolation setting and keys.
- Click the diamond next to a property to insert or update its value at the playhead. An empty diamond indicates that there is no key there. Double-clicking a free spot in a child track inserts a key at the snapped time. Clicking a key selects that property and seeks to the key.
- Dragging a property key changes its time on that track alone. Hollow diamonds on the parent summarize all keyed times. Drag a parent diamond to move all child keys at that time together. Preserve their relative spacing during multi-selection and undo the move as one action. Preview collisions and require an explicit choice before replacing existing keys.
- Collapsing a row or filtering the list changes visibility only. Keep the time ruler and names fixed while scrolling. Use a stable node identifier and property for track identity, including when two nodes have the same display name.

The timeline follows the separate [3D transform tracks in Godot](https://docs.godotengine.org/en/stable/tutorials/animation/animation_track_types.html). The parent summaries and viewport tool selection are specific to this proposal.

## Direct manipulation

![Move, Rotate and Scale at the same wrist pivot](bone-transform-tools.png)

Draw tapered octahedral bones with shaded faces, round joints and dark outlines. Use cyan for the active bone and silver for the rest. **In Front** shows joints through the mesh. **Selected chain** keeps overlapping fingers and the other arm out of the way. Both controls affect display only.

Use the same joint pivot for all three tools. Move uses arrowheads and plane handles, Rotate uses three colored rings with subdued rear arcs and a white view ring, and Scale uses square handles. Keep the active bone visible underneath. Match the illustrated Blender-style axis palette across all three tools.

- **Rotate** is the default. Drag a ring or press R and constrain with X, Y or Z. **Move** (G) translates a free control. On a connected hand or foot, dragging the tip uses a two-bone inverse kinematics solver with a visible elbow or knee direction control. Preserve segment lengths and show unreachable targets. **Direct offset** deliberately allows local translation. **Scale** (S) defaults to uniform scale.
- Use local or world axes. Store local pose changes separately from bind transforms. A group transform applies once per selected chain root. Esc cancels a drag. A completed drag is one draft undo step. Reset restores the evaluated pose for an edit or the starting pose for a new clip.
- Adapt SimpleCut's MoveGizmo projection and hit testing from desktop/viewport/move_gizmo.cpp to the pose handles. Radius is 17% of the smaller pane dimension clamped to 34–82 px, stroke 3 px, labels 13 px bold, X #f45168, Y #8cce43 and Z #4595ff. Test perspective, edge-on rings and high DPI in each available pane.

## Implementation and checks

Extend Timeline with selectable rows and snapped keys. Use Scene, Clip and Channel for evaluation, View's existing selection for picking and the existing clip writer for output. Store time in seconds, use frames for editing, and show degrees while storing normalized quaternions. Start with stepped and linear interpolation with shortest-path rotation. Preserve untouched imported cubic tracks. For dense source clips, edit a sparse correction layer with identity keys at the bounds of a correction range. Evaluate it over the original before baking only affected tracks. Sample constrained motion between keys, verify contact error and refine where needed.

Verify a blank rig, a copied clip, a cancelled drag, a rotated parent, multi-selection, timeline undo, loop closure and independent source data. Reopen a GLB and an FBX export, compare poses between keys and verify that skin bindings and channel targets survive. These are acceptance checks for future implementation.

The interaction follows [Godot's animation tracks and keys](https://docs.godotengine.org/en/stable/tutorials/animation/introduction.html) and [Blender's pose offsets](https://docs.blender.org/manual/en/3.5/animation/armatures/posing/introduction.html).

The illustration uses a posed rendering of [First Person arms](https://sketchfab.com/3d-models/first-person-arms-e3c42c05b22944e5839deb8e003f0987) by [DJMaesen](https://sketchfab.com/bumstrum), licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
