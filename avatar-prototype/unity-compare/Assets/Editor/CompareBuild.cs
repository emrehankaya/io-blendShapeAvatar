// Builds the comparison player without opening the editor's window:
//   Unity -batchmode -quit -projectPath unity-compare -executeMethod CompareBuild.Mac | IOS | Android
// Everything a project normally keeps as assets made by hand (the render pipeline's settings, the materials, the
// scene with its camera, light and sky) is made here, under Assets/Generated, so that the settings the comparison
// was run with are written down in one place: 4x MSAA, HDR, one shadowed directional light with soft shadows on a
// 2048 map, image-based light and a sky from the same HDRI as the Filament "ev" scene, neutral tone mapping.
using System.IO;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.SceneManagement;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;

public static class CompareBuild
{
    const string Gen = "Assets/Generated";
    const string Id = "com.emrehan.unitycompare";

    static Cubemap Environment(string path, int size, TextureImporterCubemapConvolution convolution)
    {
        AssetDatabase.ImportAsset(path, ImportAssetOptions.ForceUpdate);
        var importer = (TextureImporter)AssetImporter.GetAtPath(path);
        importer.textureShape = TextureImporterShape.TextureCube;
        importer.sRGBTexture = false;
        importer.mipmapEnabled = true;
        importer.maxTextureSize = size;
        var settings = new TextureImporterSettings();
        importer.ReadTextureSettings(settings);
        settings.generateCubemap = TextureImporterGenerateCubemap.Cylindrical;
        settings.cubemapConvolution = convolution;
        importer.SetTextureSettings(settings);
        importer.SaveAndReimport();
        return AssetDatabase.LoadAssetAtPath<Cubemap>(path);
    }

    static string Setup()
    {
        if (Directory.Exists(Gen)) AssetDatabase.DeleteAsset(Gen);
        AssetDatabase.CreateFolder("Assets", "Generated");

        // The render pipeline.
        var rendererData = ScriptableObject.CreateInstance<UniversalRendererData>();
        AssetDatabase.CreateAsset(rendererData, Gen + "/Renderer.asset");
        ResourceReloader.ReloadAllNullIn(rendererData, UniversalRenderPipelineAsset.packagePath);
        rendererData.postProcessData = AssetDatabase.LoadAssetAtPath<PostProcessData>(
            UniversalRenderPipelineAsset.packagePath + "/Runtime/Data/PostProcessData.asset");
        EditorUtility.SetDirty(rendererData);
        var urp = UniversalRenderPipelineAsset.Create(rendererData);
        AssetDatabase.CreateAsset(urp, Gen + "/Pipeline.asset");
        var so = new SerializedObject(urp);
        so.FindProperty("m_MSAA").intValue = 4;
        so.FindProperty("m_SupportsHDR").boolValue = true;
        so.FindProperty("m_MainLightShadowsSupported").boolValue = true;
        so.FindProperty("m_MainLightShadowmapResolution").intValue = 2048;
        so.FindProperty("m_ShadowDistance").floatValue = 3f;
        so.FindProperty("m_ShadowCascadeCount").intValue = 1;
        so.FindProperty("m_SoftShadowsSupported").boolValue = true;
        so.FindProperty("m_SoftShadowQuality").intValue = (int)SoftShadowQuality.High;
        so.ApplyModifiedPropertiesWithoutUndo();
        GraphicsSettings.defaultRenderPipeline = urp;
        int level = QualitySettings.GetQualityLevel();
        for (int i = 0; i < QualitySettings.names.Length; i++)
        {
            QualitySettings.SetQualityLevel(i, false);
            QualitySettings.renderPipeline = urp;
            QualitySettings.vSyncCount = 0;
            QualitySettings.anisotropicFiltering = AnisotropicFiltering.Enable;
        }
        QualitySettings.SetQualityLevel(level, false);

        // Materials.
        var lit = new Material(Shader.Find("Universal Render Pipeline/Lit"));
        AssetDatabase.CreateAsset(lit, Gen + "/Lit.mat");
        var sky = new Material(Shader.Find("Skybox/Cubemap"));
        sky.SetFloat("_Exposure", 0.5f);                         // the Filament scene's exposure shows its room dimmer than the HDRI's own values
        sky.SetTexture("_Tex", Environment("Assets/Env/sky.hdr", 128, TextureImporterCubemapConvolution.None));   // small: the Filament scenes blur their sky too
        AssetDatabase.CreateAsset(sky, Gen + "/Sky.mat");
        Cubemap reflection = Environment("Assets/Env/reflection.hdr", 256, TextureImporterCubemapConvolution.Specular);

        var profile = ScriptableObject.CreateInstance<VolumeProfile>();
        AssetDatabase.CreateAsset(profile, Gen + "/Look.asset");
        var tone = profile.Add<Tonemapping>(true);
        tone.mode.Override(TonemappingMode.Neutral);
        AssetDatabase.AddObjectToAsset(tone, profile);
        EditorUtility.SetDirty(profile);

        // The scene: camera, light, sky, the object that does the rest when the player starts.
        var scene = EditorSceneManager.NewScene(NewSceneSetup.EmptyScene, NewSceneMode.Single);
        RenderSettings.skybox = sky;
        RenderSettings.ambientMode = AmbientMode.Skybox;
        RenderSettings.ambientIntensity = 1.8f;
        RenderSettings.defaultReflectionMode = DefaultReflectionMode.Custom;
        RenderSettings.customReflectionTexture = reflection;
        RenderSettings.reflectionIntensity = 0.3f;    // at 1 the standard shader gives the skin a white rim at grazing angles

        var camera = new GameObject("Camera").AddComponent<Camera>();
        camera.tag = "MainCamera";
        camera.clearFlags = CameraClearFlags.Skybox;
        camera.allowMSAA = true;
        camera.allowHDR = true;
        var extra = camera.gameObject.AddComponent<UniversalAdditionalCameraData>();
        extra.renderPostProcessing = true;
        extra.renderShadows = true;

        var light = new GameObject("Light").AddComponent<Light>();
        light.type = LightType.Directional;
        light.transform.rotation = Quaternion.LookRotation(new Vector3(0.45f, -0.4f, 0.8f).normalized);   // the "ev" scene's light, z turned round
        light.color = new Color(1.0f, 0.93f, 0.84f);
        light.intensity = 1.5f;
        light.shadows = LightShadows.Soft;

        var volume = new GameObject("Look").AddComponent<Volume>();
        volume.isGlobal = true;
        volume.sharedProfile = profile;

        var bench = new GameObject("Bench").AddComponent<Bench>();
        bench.lit = lit;
        bench.cam = camera;

        string path = Gen + "/Main.unity";
        EditorSceneManager.SaveScene(scene, path);
        EditorBuildSettings.scenes = new[] { new EditorBuildSettingsScene(path, true) };

        PlayerSettings.companyName = "emrehan";
        PlayerSettings.productName = "UnityCompare";
        PlayerSettings.colorSpace = ColorSpace.Linear;
        PlayerSettings.enableFrameTimingStats = true;
        PlayerSettings.defaultInterfaceOrientation = UIOrientation.Portrait;
        PlayerSettings.SplashScreen.show = false;
        PlayerSettings.runInBackground = true;       // a player started from a shell has no focus, and would wait for it
        AssetDatabase.SaveAssets();
        return path;
    }

    static void Build(BuildTarget target, string location)
    {
        string scene = Setup();
        var report = BuildPipeline.BuildPlayer(new BuildPlayerOptions
        {
            scenes = new[] { scene }, locationPathName = location, target = target, options = BuildOptions.None,
        });
        Debug.Log("COMPAREBUILD " + report.summary.result + " " + report.summary.totalSize + " bytes, " + report.summary.totalErrors + " errors");
        if (report.summary.result != UnityEditor.Build.Reporting.BuildResult.Succeeded) EditorApplication.Exit(1);
    }

    public static void Mac()
    {
        PlayerSettings.SetApplicationIdentifier(NamedBuildTarget.Standalone, Id);
        Build(BuildTarget.StandaloneOSX, "Builds/mac/UnityCompare.app");
    }

    public static void IOS()
    {
        PlayerSettings.SetApplicationIdentifier(NamedBuildTarget.iOS, Id);
        PlayerSettings.iOS.appleDeveloperTeamID = System.Environment.GetEnvironmentVariable("COMPARE_TEAM") ?? "";
        PlayerSettings.iOS.appleEnableAutomaticSigning = true;
        PlayerSettings.iOS.targetOSVersionString = "15.0";
        Build(BuildTarget.iOS, "Builds/ios");
    }

    public static void Android()
    {
        PlayerSettings.SetApplicationIdentifier(NamedBuildTarget.Android, Id);
        PlayerSettings.SetScriptingBackend(NamedBuildTarget.Android, ScriptingImplementation.IL2CPP);
        PlayerSettings.Android.targetArchitectures = AndroidArchitecture.ARM64;
        // Unity's frame pacing holds the player at a whole fraction of the display's rate; on the Galaxy A56 that
        // was 30 fps of a 120 Hz display, whatever the frame cost. The Filament app does not pace, so neither does this.
        PlayerSettings.Android.optimizedFramePacing = false;
        Build(BuildTarget.Android, "Builds/android/UnityCompare.apk");
    }
}
