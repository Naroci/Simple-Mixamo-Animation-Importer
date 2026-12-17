extends SceneTree

func _initialize():
    call_deferred("verify")

func verify():
    for file in ["rig.glb", "export.fbx"]:
        var packed = load("res://" + file)
        if not packed:
            quit(1)
            return
        var model = packed.instantiate()
        root.add_child(model)
        var players = model.find_children("*", "AnimationPlayer", true, false)
        var skeletons = model.find_children("*", "Skeleton3D", true, false)
        var body = model.find_child("Body", true, false)
        var magazine = model.find_child("Magazine", true, false)
        var slide = model.find_child("Schlitten", true, false)
        if players.size() != 1 or skeletons.size() != 1 or not body or not magazine or not slide:
            quit(2)
            return
        var player: AnimationPlayer = players[0]
        var skeleton: Skeleton3D = skeletons[0]
        var wrist = skeleton.find_bone("R_wrist_027")
        if wrist < 0:
            quit(3)
            return
        for clip in ["Idle_Unsil", "Shoot_1_Unsil", "Draw_Unsil", "Reload_Unsil"]:
            if not player.has_animation(clip):
                quit(4)
                return
            player.play(clip)
            player.advance(0)
            var first_hand = skeleton.get_bone_global_pose(wrist).origin
            var first_mag = body.to_local(magazine.global_position)
            var first_slide = body.to_local(slide.global_position)
            var hand_motion = 0.0
            var mag_motion = 0.0
            var slide_motion = 0.0
            for step in range(1, 121):
                player.seek(player.current_animation_length * step / 120.0, true)
                hand_motion = max(hand_motion, first_hand.distance_to(skeleton.get_bone_global_pose(wrist).origin))
                mag_motion = max(mag_motion, first_mag.distance_to(body.to_local(magazine.global_position)))
                slide_motion = max(slide_motion, first_slide.distance_to(body.to_local(slide.global_position)))
            print(file, " ", clip, " hand=", hand_motion, " magazine=", mag_motion, " slide=", slide_motion)
            if (clip == "Idle_Unsil") != (hand_motion < 0.0001):
                quit(5)
                return
            if clip == "Shoot_1_Unsil" and slide_motion < 0.01:
                quit(6)
                return
            if clip == "Reload_Unsil" and mag_motion < 0.1:
                quit(7)
                return
        model.free()
    print("PASS transfer playback")
    quit(0)
