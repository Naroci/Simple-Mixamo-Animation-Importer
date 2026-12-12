extends SceneTree

func _initialize():
    call_deferred("verify")

func verify():
    for file in ["Bot.glb", "Bot.fbx", "Elf.glb", "Dwarf.glb"]:
        var packed = load("res://" + file)
        if not packed:
            quit(1)
            return
        var character = packed.instantiate()
        root.add_child(character)
        var players = character.find_children("*", "AnimationPlayer", true, false)
        var skeletons = character.find_children("*", "Skeleton3D", true, false)
        if players.is_empty() or skeletons.size() != 1:
            quit(5)
            return
        var player: AnimationPlayer = players[0]
        var skel: Skeleton3D = skeletons[0]
        var clips = player.get_animation_list()
        print(file, " joints=", skel.get_bone_count(), " clips=", clips)
        var clip = "jump" if file == "Dwarf.glb" else "Walk"
        if not player.has_animation(clip):
            quit(2)
            return
        player.play(clip)
        player.advance(0.0)
        var foot_bone = -1
        for i in range(skel.get_bone_count()):
            if skel.get_bone_name(i).ends_with("LeftFoot"):
                foot_bone = i
        if foot_bone < 0:
            quit(3)
            return
        var before = skel.get_bone_global_pose(foot_bone)
        player.advance(player.current_animation_length*0.4)
        var after = skel.get_bone_global_pose(foot_bone)
        if before.is_equal_approx(after):
            quit(4)
            return
        character.free()
    print("PASS engine playback")
    quit(0)
