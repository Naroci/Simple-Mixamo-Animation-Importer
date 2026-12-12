// Run in a temporary Unity Editor project containing Assets/Bot.fbx from roundtrip.py.
using System;
using System.Linq;
using UnityEditor;
using UnityEngine;

public static class VerifyCharacter
{
    public static void Run()
    {
        const string path = "Assets/Bot.fbx";
        GameObject instance = null;
        try
        {
            var importer = (ModelImporter)AssetImporter.GetAtPath(path);
            importer.animationType = ModelImporterAnimationType.Generic;
            importer.importAnimation = true;
            importer.SaveAndReimport();
            var model = AssetDatabase.LoadAssetAtPath<GameObject>(path);
            instance = UnityEngine.Object.Instantiate(model);
            if (instance.GetComponentsInChildren<SkinnedMeshRenderer>().Length != 2)
                throw new Exception("Expected both Y Bot skinned model parts");
            var foot = instance.GetComponentsInChildren<Transform>(true)
                .First(t => t.name.EndsWith("LeftFoot", StringComparison.Ordinal));
            var clips = AssetDatabase.LoadAllAssetsAtPath(path).OfType<AnimationClip>().ToList();
            foreach (var name in new[] { "Walk", "Run" })
            {
                var clip = clips.First(c => c.name == name);
                clip.SampleAnimation(instance, 0);
                var start = foot.localToWorldMatrix;
                clip.SampleAnimation(instance, clip.length * 0.4f);
                if (foot.localToWorldMatrix == start)
                    throw new Exception(name + " did not move the foot");
            }
            Debug.Log("PASS: imported FBX character and played Walk and Run");
            EditorApplication.Exit(0);
        }
        catch (Exception error)
        {
            Debug.LogException(error);
            EditorApplication.Exit(1);
        }
        finally
        {
            if (instance != null) UnityEngine.Object.DestroyImmediate(instance);
        }
    }
}
