// Draws one of the prototype's avatars with Unity (URP) and times it the way the Filament apps time theirs,
// so that the two can be put side by side on the same phone.
//
// The avatar is read from the arrays the Filament renderer itself reads (Resources/avatar, copied there by
// prepare.sh): positions, normals, texture coordinates, triangles per part, 55 blendshape deltas, the face texture.
// What it does, by itself, once started:
//   1. the three test frames of avatar::renderTestSheet (neutral; talking smile from the left; blink from the right), 640 px each
//   2. the off-screen timing of avatar::drawingSpeed: 300 frames with the same changing blendshapes and camera, each
//      waited for until the GPU has finished it, at the sizes the iPhone's -fps uses
//   3. on screen for a while, counting the frames each second, as -perf does
// and writes unity_sheet.png and unity_result.json into the app's own documents folder.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.Rendering.Universal;
using Debug = UnityEngine.Debug;

[DefaultExecutionOrder(-32000)]
public class Bench : MonoBehaviour
{
    public Material lit;
    public Camera cam;
    public int onScreenSeconds = 60;
    public int offScreenFrames = 300;

    SkinnedMeshRenderer face;
    string[] names;
    float lipDose;
    Vector3 target;
    const float Distance = 1.05f, Pitch = 2f, Focal = 85f;      // the scene presets' "lens 85 1.05 2"
    long frameBegan;                                            // this script runs first in a frame
    int jaw, blinkL, blinkR, smileL, smileR, close;
    readonly StringBuilder json = new StringBuilder();

#if UNITY_IOS && !UNITY_EDITOR
    [DllImport("__Internal")] static extern double BenchFootprintMB();
#endif

    static double MemoryMB()
    {
#if UNITY_IOS && !UNITY_EDITOR
        return BenchFootprintMB();
#elif UNITY_ANDROID && !UNITY_EDITOR
        using (var debug = new AndroidJavaClass("android.os.Debug")) return debug.CallStatic<long>("getPss") / 1024.0;   // kB
#else
        return UnityEngine.Profiling.Profiler.GetTotalReservedMemoryLong() / 1048576.0;
#endif
    }

    void Update() { frameBegan = Stopwatch.GetTimestamp(); }

    static T[] Array<T>(string name) where T : struct
    {
        byte[] bytes = Resources.Load<TextAsset>("avatar/" + name).bytes;
        var a = new T[bytes.Length / Marshal.SizeOf<T>()];
        Buffer.BlockCopy(bytes, 0, a, 0, bytes.Length);
        return a;
    }

    static float F(string s) => float.Parse(s, CultureInfo.InvariantCulture);

    // The renderer's world is right-handed, y up, the face looking along +z; Unity's is left-handed: z is turned
    // round (and the triangles' winding with it), so the picture is not mirrored.
    static Vector3 V(float[] a, int i) => new Vector3(a[3 * i], a[3 * i + 1], -a[3 * i + 2]);

    void Build()
    {
        float[] pos = Array<float>("positions"), nrm = Array<float>("normals"), uv = Array<float>("uvs"), deltas = Array<float>("deltas");
        int[] idx = Array<int>("indices");
        names = Resources.Load<TextAsset>("avatar/names").text.Split(new[] { '\n', '\r' }, StringSplitOptions.RemoveEmptyEntries);
        foreach (string line in Resources.Load<TextAsset>("avatar/config").text.Split('\n'))
            if (line.StartsWith("lipdose")) lipDose = F(line.Split(' ')[1]);
        int n = pos.Length / 3;
        var vertices = new Vector3[n];
        var normals = new Vector3[n];
        var uvs = new Vector2[n];
        for (int i = 0; i < n; i++)
        {
            vertices[i] = V(pos, i);
            normals[i] = V(nrm, i);
            uvs[i] = new Vector2(uv[2 * i], uv[2 * i + 1]);
        }
        var mesh = new Mesh { indexFormat = IndexFormat.UInt32, vertices = vertices, normals = normals, uv = uvs };

        var materials = new List<Material>();
        var parts = new List<int[]>();
        Color sclera = Color.clear;
        string[] job = Resources.Load<TextAsset>("avatar/job").text.Split('\n');
        foreach (string line in job)
        {
            string[] w = line.Split(' ');
            if (w[0] == "sclera") sclera = new Color(F(w[1]), F(w[2]), F(w[3]));
            if (w[0] == "target") target = new Vector3(F(w[1]), F(w[2]), -F(w[3]));
        }
        Texture2D skin = null;
        foreach (string line in job)
        {
            string[] w = line.Split(' ');
            if (w[0] != "part") continue;
            int offset = int.Parse(w[3]), count = int.Parse(w[4]);
            var tri = new int[count];
            for (int i = 0; i < count; i += 3)
            {
                tri[i] = idx[offset + i];
                tri[i + 1] = idx[offset + i + 2];
                tri[i + 2] = idx[offset + i + 1];
            }
            parts.Add(tri);
            var m = new Material(lit);
            var colour = new Color(F(w[5]), F(w[6]), F(w[7]));
            if (w[1].EndsWith(":sclera") && sclera.a > 0) colour = sclera;
            if (w[9] != "-")
            {
                int tw = int.Parse(w[10]), th = int.Parse(w[11]);
                skin = new Texture2D(tw, th, TextureFormat.RGBA32, true, false);
                skin.SetPixelData(Resources.Load<TextAsset>("avatar/face").bytes, 0);
                skin.Apply(true, true);
                skin.anisoLevel = 4;
                m.SetTexture("_BaseMap", skin);
                colour = Color.white;
            }
            m.SetColor("_BaseColor", colour);
            m.SetFloat("_Smoothness", 1 - F(w[8]));
            materials.Add(m);
        }
        mesh.subMeshCount = parts.Count;
        for (int s = 0; s < parts.Count; s++) mesh.SetTriangles(parts[s], s, false);

        var d = new Vector3[n];
        for (int k = 0; k < names.Length; k++)
        {
            int at = k * n;
            for (int i = 0; i < n; i++) d[i] = V(deltas, at + i);
            mesh.AddBlendShapeFrame(names[k], 100f, d, null, null);
        }
        mesh.RecalculateBounds();

        var go = new GameObject("Avatar");
        face = go.AddComponent<SkinnedMeshRenderer>();
        face.sharedMesh = mesh;
        face.sharedMaterials = materials.ToArray();
        face.localBounds = mesh.bounds;
        face.updateWhenOffscreen = true;
        face.shadowCastingMode = ShadowCastingMode.On;
        face.receiveShadows = true;

        jaw = Index("jawOpen"); blinkL = Index("eyeBlinkLeft"); blinkR = Index("eyeBlinkRight");
        smileL = Index("mouthSmileLeft"); smileR = Index("mouthSmileRight"); close = Index("mouthClose");
        cam.fieldOfView = 2 * Mathf.Atan(12f / Focal) * Mathf.Rad2Deg;      // Filament's lens: a sensor 24 mm high
        cam.nearClipPlane = 0.05f;
        cam.farClipPlane = 50f;
    }

    int Index(string name) => System.Array.IndexOf(names, name);

    void Pose(float yaw, float aspect, params (int shape, float weight)[] shapes)
    {
        for (int k = 0; k < names.Length; k++) face.SetBlendShapeWeight(k, k == close ? 100 * lipDose : 0);
        foreach (var (shape, weight) in shapes)
            if (shape >= 0) face.SetBlendShapeWeight(shape, 100 * (weight + (shape == close ? lipDose : 0)));
        float d = Distance * (aspect < 0.72f ? Mathf.Min(0.72f / aspect, 1.25f) : 1f);       // as composeJob does for a narrow picture
        float y = yaw * Mathf.Deg2Rad, p = Pitch * Mathf.Deg2Rad;
        cam.transform.position = target + new Vector3(d * Mathf.Sin(y) * Mathf.Cos(p), d * Mathf.Sin(p), -d * Mathf.Cos(y) * Mathf.Cos(p));
        cam.transform.LookAt(target, Vector3.up);
    }

    void Animate(int i, float aspect)       // avatar::drawingSpeed's frame i
    {
        float t = i / 30f;
        float blink = i % 90 < 4 ? 1 : 0;
        Pose(18 * Mathf.Sin(t * 0.5f), aspect, (jaw, Mathf.Max(0, Mathf.Sin(t * 3.1f)) * 0.35f), (blinkL, blink), (blinkR, blink));
    }

    void Draw(RenderTexture rt)
    {
        var request = new UniversalRenderPipeline.SingleCameraRequest { destination = rt };
        cam.aspect = (float)rt.width / rt.height;
        RenderPipeline.SubmitRenderRequest(cam, request);
    }

    static RenderTexture Target(int w, int h) => new RenderTexture(w, h, 24, RenderTextureFormat.ARGB32) { antiAliasing = 4 };

    static double Seconds(long from) => (Stopwatch.GetTimestamp() - from) / (double)Stopwatch.Frequency;

    void Say(string line) { Debug.Log("UNITYBENCH " + line); }

    IEnumerator Start()
    {
        Application.runInBackground = true;
        Application.targetFrameRate = 1000;
        QualitySettings.vSyncCount = 0;
        Screen.sleepTimeout = SleepTimeout.NeverSleep;
        bool brief = System.Array.IndexOf(Environment.GetCommandLineArgs(), "-brief") >= 0;
        if (brief) { onScreenSeconds = 5; offScreenFrames = 60; }
        long began = Stopwatch.GetTimestamp();
        Build();
        double buildSeconds = Seconds(began);
        DynamicGI.UpdateEnvironment();
        var endOfFrame = new WaitForEndOfFrame();
        var one = new Texture2D(1, 1, TextureFormat.RGBA32, false);
        Pose(0, 1);
        for (int i = 0; i < 30; i++) yield return null;
        json.Append("{\n \"unity\": \"" + Application.unityVersion + "\", \"device\": \"" + SystemInfo.deviceModel + "\", \"graphics\": \""
                    + SystemInfo.graphicsDeviceType + "\", \"gpu\": \"" + SystemInfo.graphicsDeviceName + "\",\n");
        json.Append(string.Format(CultureInfo.InvariantCulture, " \"screen\": [{0}, {1}], \"refresh_hz\": {2:0.#}, \"avatar_build_seconds\": {3:0.000},\n",
                                  Screen.width, Screen.height, Screen.currentResolution.refreshRateRatio.value, buildSeconds));

        // 1. The three test frames.
        cam.enabled = false;
        yield return endOfFrame;
        const int side = 640;
        var tile = Target(side, side);
        var sheet = new Texture2D(3 * side, side, TextureFormat.RGBA32, false);
        for (int k = 0; k < 3; k++)
        {
            if (k == 0) Pose(0, 1);
            if (k == 1) Pose(28, 1, (jaw, 0.5f), (smileL, 0.6f), (smileR, 0.6f));
            if (k == 2) Pose(-25, 1, (blinkL, 1), (blinkR, 1));
            yield return null;                              // the pose is skinned in the frame's own pass
            yield return endOfFrame;
            Draw(tile);
            RenderTexture.active = tile;
            sheet.ReadPixels(new Rect(0, 0, side, side), k * side, 0, false);
            RenderTexture.active = null;
        }
        File.WriteAllBytes(Path.Combine(Application.persistentDataPath, "unity_sheet.png"), sheet.EncodeToPNG());
        Say("sheet written");

        // 2. Off screen, each frame waited for: the whole of a frame's work (from the frame's first script to the
        // GPU having finished the picture), and the drawing alone.
        json.Append(" \"off_screen\": [\n");
        int[][] sizes = { new[] { 1170, 1560 }, new[] { 1170, 2532 }, new[] { 1080, 2340 } };
        for (int s = 0; s < sizes.Length; s++)
        {
            int w = sizes[s][0], h = sizes[s][1];
            var rt = Target(w, h);
            float aspect = (float)w / h;
            for (int i = 0; i < 10; i++)                     // uploads and shadow maps settle before timing
            {
                yield return null;
                Animate(0, aspect);
                yield return endOfFrame;
                Draw(rt);
            }
            double whole = 0, drawing = 0;
            for (int i = 0; i < offScreenFrames; i++)
            {
                yield return null;
                Animate(i, aspect);
                yield return endOfFrame;
                long t = Stopwatch.GetTimestamp();
                Draw(rt);
                RenderTexture.active = rt;
                one.ReadPixels(new Rect(w / 2, h / 2, 1, 1), 0, 0, false);         // returns when the GPU has drawn the frame
                RenderTexture.active = null;
                drawing += Seconds(t);
                whole += Seconds(frameBegan);
            }
            rt.Release();
            string line = string.Format(CultureInfo.InvariantCulture, "  {{\"width\": {0}, \"height\": {1}, \"frames\": {2}, \"frame_ms\": {3:0.00}, \"fps\": {4:0.0}, \"drawing_ms\": {5:0.00}}}",
                                        w, h, offScreenFrames, 1000 * whole / offScreenFrames, offScreenFrames / whole, 1000 * drawing / offScreenFrames);
            json.Append(line + (s + 1 < sizes.Length ? ",\n" : "\n"));
            Say("off screen " + line);
        }
        json.Append(" ],\n");

        // 3. On screen.
        cam.enabled = true;
        cam.ResetAspect();
        float screenAspect = (float)Screen.width / Screen.height;
        for (int i = 0; i < 30; i++) { Animate(i, screenAspect); yield return null; }
        var perSecond = new List<int>();
        var timings = new FrameTiming[1];
        double cpu = 0, gpu = 0;
        int timed = 0, frame = 0, inThisSecond = 0;
        double memoryMost = 0;
        long started = Stopwatch.GetTimestamp(), second = started;
        while (Seconds(started) < onScreenSeconds)
        {
            Animate(frame++, screenAspect);
            yield return null;
            inThisSecond++;
            FrameTimingManager.CaptureFrameTimings();
            if (FrameTimingManager.GetLatestTimings(1, timings) > 0 && timings[0].cpuFrameTime > 0)
            {
                cpu += timings[0].cpuFrameTime;
                gpu += timings[0].gpuFrameTime;
                timed++;
            }
            if (Seconds(second) >= 1)
            {
                perSecond.Add(inThisSecond);
                inThisSecond = 0;
                second += Stopwatch.Frequency;
                memoryMost = Math.Max(memoryMost, MemoryMB());
                if (perSecond.Count % 10 == 0) Say("on screen " + perSecond.Count + " s: last second " + perSecond[perSecond.Count - 1] + " fps");
            }
        }
        double total = Seconds(started);
        perSecond.Sort();
        string result = string.Format(CultureInfo.InvariantCulture,
            " \"on_screen\": {{\"seconds\": {0:0.0}, \"frames\": {1}, \"mean_fps\": {2:0.0}, \"min_fps\": {3}, \"cpu_frame_ms\": {4:0.00}, \"gpu_frame_ms\": {5:0.00}, \"memory_mb\": {6:0}}}\n}}\n",
            total, frame, frame / total, perSecond.Count > 0 ? perSecond[0] : 0, timed > 0 ? cpu / timed : 0, timed > 0 ? gpu / timed : 0, memoryMost);
        json.Append(result);
        Say("on screen " + result.Trim());
        File.WriteAllText(Path.Combine(Application.persistentDataPath, "unity_result.json"), json.ToString());
        Say("done " + Application.persistentDataPath);
        if (Application.platform != RuntimePlatform.IPhonePlayer) Application.Quit();
    }
}
