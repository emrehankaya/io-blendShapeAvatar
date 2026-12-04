# Real-time rendering engine choice for a runtime-generated realistic head avatar (macOS → iOS → Android), with emphasis on Unity — state as of 2 December 2026

Reading notes for the report writer:
- Everything under "Cited Findings" was read in this session (official docs, release feeds, GitHub API/headers, forum threads). Dates are given where the source had them.
- Where a source was only seen as a search snippet (page itself returned 403 or was truncated) it is marked "(snippet only)".
- "Inferences" are my reasoning; "Gaps" lists what could not be confirmed. Items marked "background knowledge" were NOT re-verified in this session and must not be presented as sourced facts.
- Use case assumed throughout: one head-and-shoulders mesh (~30k vertices, 52 blendshapes, 2K textures) built at runtime from arrays, per-frame weights synced to audio, skin/eye shading + IBL, >=30 fps on mid-range Android, optional video recording. Existing code: native SwiftUI iOS app on SceneKit + small Android prototypes on SceneView/Filament.

---

## 1. Unity today: versions, render pipelines, licensing/pricing

### Takeaway
As of 2 Dec 2026 the current LTS is Unity 6.3 LTS (released 4 Dec 2025, supported to Dec 2027); the newest shipped release is Unity 6.6 (31 Aug 2026), Unity 6.7 LTS is scheduled for Q4 2026 (beta announced, final release not confirmed), and Unity 7 (CoreCLR) is announced for Q1 2027. URP is the only pipeline that targets iOS/Android and the only one receiving new features; HDRP is in maintenance mode and has no mobile support; the Built-in pipeline is deprecated since 6.5. Licensing is seat-based only (Runtime Fee cancelled 12 Sep 2024): Personal is free up to USD 200k revenue+funding with an optional splash screen, Pro is USD 2,310/seat/year.

### Cited Findings
Versions and dates
- Release table: Unity 6.0 LTS released 29 Apr 2024 (support ended 16 Oct 2026; extended LTS to 16 Oct 2027); 6.1 on 23 Apr 2025; 6.2 on 12 Aug 2025; **6.3 LTS on 4 Dec 2025 (support to 4 Dec 2027, extended LTS to 4 Dec 2028; latest patch 6000.3.29f1, 19 Nov 2026)**; 6.4 on 18 Mar 2026 (support ended 17 Jun 2026); 6.5 on 15 Jun 2026 (ended 31 Aug 2026); **6.6 on 31 Aug 2026 (currently supported; latest patch 6000.6.11f1, 26 Nov 2026)** — [endoflife.date/unity](https://endoflife.date/unity)
- Unity's own announcement of 6.3 LTS is dated 4 Dec 2025; supported until December 2027, with an extra year for Enterprise/Industry — [Unity blog: Unity 6.3 LTS is now available](https://unity.com/blog/unity-6-3-lts-is-now-available)
- Unity 6.4 editor build 6000.4.0f1 dated 18 Mar 2026; 6.4 is a "Supported" (non-LTS) update release — [Unity release notes 6000.4.0f1](https://unity.com/releases/editor/whats-new/6000.4.0f1)
- Unity 6.6 was described as the last non-LTS release before Unity 6.7 LTS, "scheduled for release in the fourth quarter of this year" (snippet only) — [Digital Today on Unity 6.6](https://www.digitaltoday.co.kr/en/view/99057/unity-releases-unity-6-6-to-improve-development-and-build-speeds). A Unity forum listing dated 19 Nov 2026 carries "Unity 6.7 Beta is now available" (snippet only) — [Unity Discussions releases tag](https://discussions.unity.com/tag/releases/160055). Unity's render-pipeline strategy page also calls 6.7 an LTS "due at the end of the year" — [Render Pipelines strategy for 2026](https://unity.com/topics/render-pipelines-strategy-for-2026)
- Unity 7 was announced at Unite Seoul (July 2026); a December 2026 beta/"preview" and a Q1 2027 release are targeted; CoreCLR ships with Unity 7; Unity 7 is positioned as a direct continuation of Unity 6 with foundational pieces (CoreCLR, Surface Cache GI) shipped first inside Unity 6.x releases (snippets only) — [Unity: Unite Seoul 2026 keynote recap](https://unity.com/blog/unite-seoul-keynote-2026-recap); [Unity news: Unity 7 roadmap revealed at Unite Seoul](https://unity.com/news/unity-7-roadmap-revealed-at-unite-seoul); [GameDev.net: Unity 7 to launch in Q1 2027](https://gamedev.net/news/4582-unity-7-to-launch-in-q1-2027-new-engine-is-a-direct-continuation-of-unity-6/)

Render pipelines
- URP is Unity's main focus ("heavily investing in enhancing its visual capabilities"). Planned URP items listed: physical light units, pre/auto exposure, physical sky, real-time GI, screen-space reflections, on-tile post-processing for mobile. **Subsurface scattering, skin, hair or eye shading are not on the list.** — [Render Pipelines strategy for 2026](https://unity.com/topics/render-pipelines-strategy-for-2026)
- HDRP: "no new features are planned for HDRP"; maintenance covers stability, regressions and critical issues; the only new platform named is Nintendo Switch 2 (official in 6.5) — [Render Pipelines strategy for 2026](https://unity.com/topics/render-pipelines-strategy-for-2026)
- Built-in Render Pipeline: marked deprecated in Unity 6.5; "strictly do not recommend it for any new titles"; remains available at least through 6.7 LTS, supported at least until end of 2028 (2029 for Enterprise/Industry); "a removal date has not yet been decided" — [Render Pipelines strategy for 2026](https://unity.com/topics/render-pipelines-strategy-for-2026)
- HDRP platform list (HDRP 17.3 docs, Unity 6.x) contains desktop/console targets only; "HDRP doesn't support OpenGL or OpenGL ES devices" and only works where compute shaders are supported; no iOS or Android entry exists in any HDRP version's list — [HDRP 17.3 System Requirements](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.3/manual/System-Requirements.html)
- URP supports Metal, Vulkan, OpenGL ES 3.0+ and WebGPU among others — [URP requirements and compatibility (6000.6)](https://docs.unity.com/en-us/engine/6000.6/manual/render-pipelines/universal-render-pipeline/requirements.md)
- "Unified rendering" (announced Unite 2024, roadmap entry dated 2 Apr 2025, status "Planned") is described by Unity staff as refactoring URP and HDRP back ends towards a unified authoring experience — an iterative process, not a single merged pipeline; a unified Render Graph already landed in 6.3 — [Unity Discussions: Unified Rendering](https://discussions.unity.com/t/unified-rendering/1519264); [Unified renderer coming to Unity Next Gen (after 6)](https://discussions.unity.com/t/unified-renderer-coming-to-unity-next-gen-after-6/1522190); [Render Graph updates in Unity 6.3](https://discussions.unity.com/t/render-graph-updates-in-unity-6-3/1668122)

Licensing and pricing (official page, © 2026)
- Unity Personal: free; available to customers with up to **USD 200,000** revenue and funding (threshold raised from 100k with Unity 6 on 17 Oct 2024); "Splash screen optional with Unity 6" — [Unity pricing updates](https://unity.com/products/pricing-updates)
- Unity Pro: required when funding or annual revenue exceeds USD 200,000 (band USD 200,001–24,999,999 in effect since 1 Jan 2025); **USD 2,310/seat/year prepaid or USD 210/seat/month**, after a **5% increase effective 12 Jan 2026** (existing subscribers at next renewal) — [Unity pricing updates](https://unity.com/products/pricing-updates)
- Unity Enterprise: required above USD 25 million annual revenue; custom pricing, minimum subscription may apply; also +5% from 12 Jan 2026 — [Unity pricing updates](https://unity.com/products/pricing-updates)
- Runtime Fee: cancelled 12 Sep 2024, effective immediately; it never applied to any game — [Unity pricing updates](https://unity.com/products/pricing-updates)
- From Unity 6.3, Havok Physics is no longer included with Pro/Enterprise/Industry (irrelevant for an avatar, noted for completeness) — [Unity pricing updates](https://unity.com/products/pricing-updates)

### Inferences
- For this project Unity means URP on Metal (macOS/iOS) and Vulkan (Android). HDRP — the only Unity pipeline with built-in skin SSS, eye and hair shading — cannot be used on phones, and Unity has stated no plan to add those features to URP in 2026.
- Version choice in Dec 2026: 6.3 LTS is the safe LTS today; 6.7 LTS is imminent and would be the natural base for a 2027 product; Unity 7 (Q1 2027) is advertised as a non-breaking continuation but is unproven.
- Cost: a solo developer/small company under USD 200k revenue+funding pays nothing and may remove the splash screen; above that it is USD 2,310 per seat per year, no royalty.

### Gaps
- Final release date of Unity 6.7 LTS not confirmed (only "Q4 2026" and a beta announcement around 19 Nov 2026).
- I could not open the Unity 7 keynote recap body; Unity 7 rendering content beyond "Surface Cache GI" and whether a unified URP ships in 7.0 is unconfirmed. One unverified forum user claim says an earlier "Unity 7" roadmap was cancelled in 2025; treat as noise.
- The prior Pro price (before the 5% rise) was not on the page; simple arithmetic suggests ~USD 2,200/yr but this was not read from a source.
- Exact definition of the USD 200k test ("revenue and funding", trailing 12 months, entity-level) should be read in the Unity Editor Software Terms; not fetched.
- Whether the "splash screen optional" rule has any conditions (e.g., only Unity 6+ editors) beyond the one-line statement was not verified.

---

## 2. Unity as a Library (UaaL): embedding in native Swift/SwiftUI and Kotlin/Compose apps

### Takeaway
UaaL is still officially supported in Unity 6.3–6.6 on iOS and Android, but with hard documented limits: full-screen rendering only, a single runtime instance, 80–180 MB retained after unload, no reload after quit on iOS, and Unity explicitly says it "might not work in all scenarios". Embedding Unity as a sized subview inside SwiftUI/Compose is a community workaround (re-parenting Unity's root view), not a supported feature.

### Cited Findings
- Purpose and platforms: "Unity as a Library is intended for specialist users who use native platform technologies such as Java/Android, Objective C/iOS, or Windows Win32/UWP"; supported platforms are Android, iOS, Windows and UWP. **macOS is not in the list.** — [Unity 6.3 manual: Use Unity as a Library](https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/cross-platform-features/unityasa-library)
- Documented limitations (Android and iOS): "Only full-screen rendering is supported. However, if you are a Unity Industry customer, the limitations and features might differ."; "When Unity is in an unloaded state (after calling Application.Unload), it retains some amount of memory (between 80-180Mb) to be able to instantly switch back and run again in the same process"; iOS: after `Application.Quit` "it's not possible to reload Unity again in the same app session"; "You can't load more than one instance of the Unity runtime, or integrate more than one Unity runtime"; "You might need to adapt your native and managed plug-ins"; "Unity doesn't control the runtime lifecycle, so it might not work in all scenarios" — [Unity 6.3 manual: Use Unity as a Library](https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/cross-platform-features/unityasa-library)
- iOS mechanics: build the Xcode project from Unity; it contains a `UnityFramework` target (produces `UnityFramework.framework`; no prebuilt framework is exported) and a thin `Unity-iPhone` launcher; combine both Xcode projects in one workspace and embed the framework. Control via the Objective-C `UnityFramework` class: `getInstance`, `runEmbeddedWithArgc:argv:appLaunchOpts:` ("when other Views exist"), `showUnityWindow`, `pause:`, `unloadApplication` ("will release most of the memory it occupies, but not all of it"), `quitApplication:` ("You won't be able to run Unity again in the same process"), `sendMessageToGOWithName:functionName:message:` (single string argument). "Unity as a Library only supports full-screen rendering, and doesn't support rendering on part of the screen." — [Unity 6.3 manual: Unity as a Library on iOS](https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/iphone/ios-developing/unityasa-library-ios); sample repo [Unity-Technologies/uaal-example](https://github.com/Unity-Technologies/uaal-example/blob/master/docs/ios.md)
- Unity 6.6 iOS docs note that the Swift Xcode project type does not support Unity as a Library (snippet only) — [Unity 6.6 manual: UaaL iOS](https://docs.unity3d.com/Manual/UnityasaLibrary-iOS.html)
- Android mechanics: the exported Gradle project has a `unityLibrary` module ("contains the Unity runtime and Player data") and a thin `launcher` module you replace with your app; include `unityLibrary` via `settings.gradle`. Host classes: `UnityPlayerForActivityOrService` (Activity/Service) or `UnityPlayerForGameActivity` (GameActivity). Lifecycle callbacks `onUnityPlayerLoaded`, `onUnityPlayerUnloaded` ("unloads all Scenes, but keeps everything else loaded in the memory"), `onUnityPlayerQuitted` ("The process that was running Unity ends after this call"). Extra Android limits: not compatible with Xamarin; "You can't integrate Unity Runtime Library as a dynamic module with Play Feature Delivery." — [Unity 6.3 manual: Unity as a Library on Android](https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/android/developing/unityasa-library)
- SwiftUI workaround: wrap Unity's root view in a `UIViewControllerRepresentable` and re-parent it as a subview; author warns it is "not guaranteed to always work because we don't know when and if Unity will make its root view a subview of something else internally" — [David Peicho: Unity–SwiftUI integration revisited](https://davidpeicho.github.io/blog/unity-swiftui-integration-revisited); reference project [bdeweygit/unity-swiftui](https://github.com/bdeweygit/unity-swiftui); an Apple-forum user reports Unity "always has to be opened FullScreen" and overlaying SwiftUI felt uncomfortable — [Apple Developer Forums 718234](https://developer.apple.com/forums/thread/718234)
- Size/startup data points (none are official UaaL numbers): a developer embedding a Unity export in an Android Studio project reported ~170 MB+ final app versus a 30–35 MB standalone Unity build (a reply attributes the difference to host Gradle setup) — [Unity Discussions 1608014](https://discussions.unity.com/t/issues-with-embedding-a-unity-game-on-the-native-platform/1608014); switching IL2CPP code generation to "Smaller Builds" cut one project's `libil2cpp.so` from 109.2 MB to 56.5 MB and startup by ~0.5–0.8 s — [Unity Discussions: libil2cpp.so is too big](https://discussions.unity.com/t/libil2cpp-so-is-too-big/1603857); Unity's Unity 6.5 measurements: ThinLTO on `libunity.so` gives −5.7% Time-to-Full-Display for +3.3% APK size — [Unity Discussions: LTO optimizations in Unity 6.5](https://discussions.unity.com/t/boosting-android-performance-with-lto-optimizations-in-unity-6-5/1720008); older Unity iOS docs say an empty project "might be around 20MB in the App Store" without size optimisations disabled — [Unity 2021.1 manual: iOS player size](https://docs.unity3d.com/2021.1/Documentation/Manual/iphone-playerSizeOptimization.html)

### Inferences
- A talking-head avatar normally sits inside app UI (chat bubble, card, recording screen). Officially UaaL gives only a full-screen Unity surface that you show/hide; a partial-screen avatar inside SwiftUI/Compose depends on unsupported view re-parenting on iOS and equivalent FrameLayout tricks on Android (the Android doc page read here documents no partial-view API).
- Native↔Unity data transfer is the weak point for this project: the documented bridge is `UnitySendMessage` with one string. Passing 30k vertices × 52 blendshape deltas and a 2K texture from Swift/Kotlin into C# needs a custom native plug-in (shared memory / P/Invoke pointers) on both platforms, or the mesh-building code must itself move into C#.
- The retained 80–180 MB after unload, the single instance rule and the engine's baseline (tens of MB of binaries: `libunity.so` + `libil2cpp.so` + data) are significant for a utility-style app; expect roughly +30–60 MB download size per platform for an IL2CPP URP build, but this is an estimate — no official UaaL size figure exists.
- No UaaL on macOS: a macOS prototype would have to be a standalone Unity player (or the Editor), not the embedded configuration that would ship on iOS.

### Gaps
- No official or well-measured figures for UaaL app-size increase, cold-start time or baseline memory on Unity 6.x were found; the numbers above are single forum reports.
- Whether Unity Industry's "different limitations" include supported partial-screen rendering, and its cost, was not researched.
- Not verified whether the view re-parenting workaround still works on Unity 6.3–6.6 with iOS 26/27.

---

## 3. Unity runtime mesh support, blendshapes, glTF and on-device ML

### Takeaway
Unity can build the mesh, blendshapes and texture at runtime (Mesh API + `AddBlendShapeFrame`), and glTFast/UnityGLTF load GLB with morph targets at runtime. Blendshape evaluation on mobile is either CPU or compute-shader GPU (one compute dispatch per mesh per active blendshape; not available on OpenGL ES). Sentis (formerly Barracuda/Inference Engine, v2.6) runs ONNX/LiteRT models on CPU or GPU compute on all platforms and Unity publishes MediaPipe-style Blaze models for it. Hard performance numbers for 52 blendshapes on mid-range Android were not found.

### Cited Findings
- `MeshDeformation.GPU` (Unity 6.6 scripting reference): "Enables Unity using compute shaders to process mesh deformations on the GPU." "Unity creates one dispatch call for each mesh and active blendshape." "MeshDeformation.GPU works on all graphics APIs that support compute shaders, except OpenGL." `GPUBatched` is recommended when rendering many skinned meshes on APIs with compute shaders — [Unity scripting reference: MeshDeformation.GPU](https://docs.unity.com/en-us/engine/current/script-reference/unityeditor/meshdeformation/gpu)
- Older docs (2021.1) list GPU skinning as available on DX11, DX12, OpenGL ES 3.1, Vulkan and consoles — [Unity 2021.1: PlayerSettings.gpuSkinning](https://docs.unity3d.com/2021.1/Documentation/ScriptReference/PlayerSettings-gpuSkinning.html)
- Historic issue-tracker entries show that blendshapes forced skinning back to the CPU on OpenGL and on Metal in older versions, and an Android "platform does not support compute shaders" error when setting blendshapes — [Unity issue: OpenGL blendshapes cause CPU skinning](https://issuetracker.unity3d.com/issues/opengl-using-models-with-blend-shapes-causes-the-skinning-to-happen-on-the-cpu-instead-of-the-gpu); [Unity issue: Metal blendshapes cause CPU skinning](https://issuetracker.unity3d.com/issues/metal-using-models-with-blend-shapes-causes-the-skinning-to-happen-on-the-cpu-instead-of-the-gpu); [Unity issue: Android compute shaders error with blendshapes](https://issuetracker.unity3d.com/issues/android-platform-does-not-support-compute-shaders-error-when-setting-blendshapes-on-android-platform)
- Runtime construction caveat: a tracked issue reports that `Mesh.AddBlendShapeFrame` gets slower as blendshapes are added consecutively (relevant to one-off build time, not per-frame cost) — [Unity issue: AddBlendShapeFrame performance](https://issuetracker.unity3d.com/issues/mesh-dot-addblendshapeframe-performance-decreases-when-consecutively-adding-blend-shapes)
- Cost scaling evidence (not mobile): community profiling on Unity 2019.4/RTX 4090 — 40 avatars with ~90 active blendshapes cost ~25 ms CPU and ~17.5 ms GPU in the editor; cost scales with the number of active (non-zero) shapes — [d4rkc0d3r blendshape cost gist](https://gist.github.com/d4rkc0d3r/f77c1e96d4aeefd0d1eaf13fb096a2de). VRChat (Unity-based) developer note: the real cost arises when blendshape weights are above zero; inactive shapes mainly cost VRAM — [VRChat Developer Update 28 Aug 2025](https://ask.vrchat.com/t/developer-update-28-august-2025/46531?page=5). An old Unity issue reports 8–11 fps on mobile when multiple blendshape meshes are on screen — [Unity issue 9212](https://issuetracker.unity.com/issues/9212/low-performance-when-multiple-meshes-using-blendshape-are-rendered-on-screen)
- glTFast (Unity-maintained `com.unity.cloud.gltfast`, Apache-2.0, last push 28 Aug 2026): feature table lists morph targets/blend shapes and sparse accessors as supported (sparse accessors only for morph targets and vertex positions); morph targets do not work with the Entities/DOTS path; 6.10.3 fixed morph targets on multi-primitive meshes; a 6.15 changelog exists — [glTFast 6.8 features](https://docs.unity3d.com/Packages/com.unity.cloud.gltfast@6.8/manual/features.html); [glTFast 6.15 changelog](https://docs.unity3d.com/Packages/com.unity.cloud.gltfast@6.15/changelog/CHANGELOG.html); [repo](https://github.com/Unity-Technologies/com.unity.cloud.gltfast)
- UnityGLTF (Khronos, MIT, last push 27 Nov 2026) lists blend shapes and sparse accessors for blend shapes as supported — [KhronosGroup/UnityGLTF](https://github.com/KhronosGroup/UnityGLTF)
- Sentis 2.6.1 (package id `com.unity.ai.inference`; renamed "Inference Engine" in 2.2 in May 2025, display name reverted to "Sentis" in 2.4; namespace remains `Unity.InferenceEngine`): "supports real-time applications across all Unity-supported platforms"; imports ONNX (opset 7–25), LiteRT/TFLite and PyTorch exported programs — [Sentis 2.6 manual](https://docs.unity3d.com/Packages/com.unity.ai.inference@2.6/manual/index.html); [Unity Discussions on the rename](https://discussions.unity.com/t/did-inference-engine-package-revert-to-the-old-sentis-name/1695183)
- Sentis back ends: `CPU` (Burst) and `GPUCompute` (compute shaders); older 2.1 docs also had `GPUPixel` for platforms without compute shaders — [BackendType API (2.5)](https://docs.unity3d.com/Packages/com.unity.ai.inference@2.5/api/Unity.InferenceEngine.BackendType.html); [Sentis 2.1 what's new](https://docs.unity3d.com/Packages/com.unity.sentis@2.1/manual/whats-new.html)
- Unity publishes ready-made Sentis/Inference Engine models on Hugging Face including `inference-engine-blaze-face`, `-blaze-hand`, `-blaze-pose`, `-whisper-tiny`, `-jets-text-to-speech`, `-midas`, `-yolo` — [huggingface.co/unity](https://huggingface.co/unity)
- MediaPipeUnityPlugin (homuler): MIT licence (bundled MediaPipe is Apache-2.0); latest release v0.16.3 on 8 Nov 2025, last push 10 Jan 2026; supports Android and iOS; "GPU mode is not supported on macOS and Windows"; face detection and face landmark detection supported on all listed platforms; on Android you must ship `libstdc++_shared.so` — [homuler/MediaPipeUnityPlugin](https://github.com/homuler/MediaPipeUnityPlugin)

### Inferences
- The avatar-building requirement is met: `new Mesh()`, `SetVertices/SetNormals/SetUVs/SetIndices`, `AddBlendShapeFrame` ×52 and `Texture2D.LoadRawTextureData`/`SetPixelData` are all runtime APIs (background knowledge for the exact method names except `AddBlendShapeFrame`). 30k vertices fit in a 16-bit index buffer; Unity also supports 32-bit indices (background knowledge).
- With audio-driven speech typically 10–25 of the 52 shapes are non-zero per frame. On Vulkan/Metal with GPU deformation that is 10–25 small compute dispatches over 30k vertices per frame — cheap in absolute terms; on CPU it is 30k × active shapes vector adds per frame, also fine for a single mesh on a mid-range phone. A single avatar is very unlikely to be blendshape-bound in Unity; fill-rate (skin shader, post-processing at high resolution) is the more likely limiter. This is reasoning, not a measurement.
- Devices or build settings that fall back to OpenGL ES get CPU blendshapes (GPU path excludes OpenGL). Targeting Vulkan on Android avoids this.
- A small audio→blendshape CNN (1D/2D convs, a few MB) is well within Sentis's operator coverage in principle (ONNX opset 7–25); MediaPipe-style Blaze models are demonstrably runnable since Unity ships them. Per-model operator support must still be checked against the supported-operators list.
- If Unity were embedded via UaaL, ML could alternatively stay native (Core ML / LiteRT) and only weights be passed to Unity each frame — but via the string-only `UnitySendMessage` bridge that means serialising 52 floats per frame to text or writing a native plug-in.

### Gaps
- No published measurement of 52-blendshape, 30k-vertex facial animation frame time on a named mid-range Android SoC in Unity 6 was found.
- Did not find a documented hard limit on the number of blendshapes per mesh in Unity; none is known to me, but no source was read.
- Did not verify the default `MeshDeformation` mode per platform in Unity 6.3–6.6, or whether GPU blendshapes are enabled by default on Android Vulkan and iOS Metal.
- Sentis performance figures for mobile (CPU vs GPUCompute) and any NNAPI/Core ML delegate support were not found; Sentis docs read here mention only CPU and GPU compute back ends.

---

## 4. Unity skin, eye and hair rendering on mobile

### Takeaway
URP has no built-in subsurface scattering, eye or hair shading model, and Unity's 2026 URP plans do not add them; Unity's Digital Human / Heretic / Enemies technology is HDRP-only and therefore not usable on phones. Realistic skin in URP on mobile means a custom or third-party shader (pre-integrated/curvature SSS in the forward pass, or a custom screen-space separable SSS render feature).

### Cited Findings
- HDRP implements SSS "using a screen-space blur technique" with settings in a Diffusion Profile; this is an HDRP feature — [HDRP 17.2: Skin and diffusive surfaces (subsurface scattering)](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.2/manual/skin-and-diffusive-surfaces-subsurface-scattering.html)
- URP's planned 2026 features (PLU, exposure, physical sky, real-time GI, SSR, on-tile post-processing) do not include SSS/skin/hair/eye — [Render Pipelines strategy for 2026](https://unity.com/topics/render-pipelines-strategy-for-2026)
- Unity's `com.unity.demoteam.digital-human` ("Library of tech features used to realize the digital human from 'The Heretic' and 'Enemies'") — last push 15 Jan 2025; its package manifest depends on `com.unity.render-pipelines.high-definition` and the README lists HDRP as a requirement (snippets from mirrors); the Asset Store product is titled "The Heretic: Digital Human (HDRP)" — [GitHub repo](https://github.com/Unity-Technologies/com.unity.demoteam.digital-human); [OpenUPM listing](https://openupm.com/packages/com.unity.demoteam.digital-human/); [Asset Store: The Heretic Digital Human (HDRP)](https://assetstore.unity.com/packages/templates/the-heretic-digital-human-hdrp-168620)
- A developer devlog implements separable SSS (Jimenez) in Unity 6 URP via a custom `ScriptableRendererFeature` + `ScriptableRenderPass` — i.e., it is possible but self-built — [bentobaux: Separable Subsurface Scattering in Unity 6](https://bentobaux.github.io/posts/separable-subsurface-scattering-in-unity-6/)
- Third-party URP options on the Asset Store: "PIDI: Skin and Eye Shaders 3 – URP Edition" (USD 40; claims scaling "from mobile to high-end desktop", Unity 6 support) — [Asset Store listing](https://assetstore.unity.com/packages/tools/particles-effects/pidi-skin-and-eye-shaders-3-urp-edition-285895); a pre-integrated (curvature-map) SSS skin shader for URP at USD 4.99 — [Asset Store listing](https://assetstore-fallback.unity.com/packages/vfx/shaders/pre-integrated-subsurface-scattering-sss-skin-shader-urp-296186)
- Meta's avatar shader reference (Unity, mobile-class Quest hardware) offers a cheap "BumpSpec" mobile shader and a heavier PBR shader and says render times stay reasonable with up to 50 avatars on Quest — a precedent for stylised-to-semi-realistic avatars on mobile GPUs — [Meta Avatars shader reference](https://developers.meta.com/horizon/documentation/unity/meta-avatars-shader-reference/)
- An 80.lv article covers material development for a realistic Unity mobile game character (title only seen) — [80.lv](https://80.lv/articles/material-development-for-realistic-unity-mobile-game-character)

### Inferences
- In Unity the "good skin/eye shading" requirement is not an out-of-the-box feature on mobile; it is a shader-authoring task (Shader Graph or HLSL in URP) of the same nature as writing a Filament `.mat` or a Metal shader: pre-integrated skin BRDF LUT, dual-lobe specular, transmission for ears, parallax/refraction + clear-coat cornea for eyes. Unity's advantage is tooling (Shader Graph, frame debugger, asset-store shaders), not built-in capability.
- A full screen-space SSS pass is feasible on mid-range Android for a single head but costs extra render targets and bandwidth; pre-integrated SSS is the usual mobile choice (general rendering knowledge, no Unity-specific benchmark found).
- A third-party shader asset is "commercial content", not a "commercial avatar SDK"; licence terms (Asset Store EULA, per-seat) would need checking against the project's no-avatar-SDK rule.

### Gaps
- I could not open the official digital-human repository README (raw URL 404 on `main`); HDRP-only status rests on mirror snippets, the Asset Store title, and the package's HDRP dependency. Licence of that package not confirmed (GitHub API reports a non-standard licence).
- No measured frame times for URP skin shaders (PIDI or custom) on a named mid-range Android phone were found.
- URP hair: no information found on a built-in URP hair model in 6.x; assumed absent.

---

## 5. Google Filament

### Takeaway
Filament is actively maintained (v1.81.0 on 17 Nov 2026, roughly weekly releases, Apache-2.0), runs on Android, iOS and macOS with Metal/Vulkan/GLES back ends, supports GPU morphing with up to 256 targets per renderable from runtime-supplied buffers, has clear coat, cloth and an approximate subsurface model plus IBL, shadows and a full post-processing stack, and is by far the smallest dependency (single-digit MB). The price is a low-level C++/Java API: no editor, no Swift API, skin quality comes from materials you write.

### Cited Findings
- Latest releases (GitHub API): **v1.81.0 published 17 Nov 2026**, v1.80.1 on 11 Nov 2026, v1.80.0 on 2 Nov 2026, v1.79.0 on 26 Oct 2026; repo last pushed 2 Dec 2026; ~20.8k stars; licence Apache-2.0 — [google/filament releases](https://github.com/google/filament/releases)
- Recent release notes: v1.81.0 adds `diffuseTransmission` / `diffuseTransmissionColor` to the lit model and glTF support for iridescence, anisotropy and diffuse transmission; v1.80.1 adds retroreflection and a persistent Vulkan pipeline cache; v1.80.0 adds a motion-vector option for TAA; v1.78.1 adds tvOS; v1.77.1 "Metal: adds support for external image handles"; several releases require recompiling materials (material version bumps) — [google/filament releases](https://github.com/google/filament/releases)
- Platforms/back ends (README): "real-time physically based rendering engine for Android, iOS, Linux, macOS, Windows, and WASM … designed to be as small as possible and as efficient as possible on Android"; OpenGL ES 3.0+ for Android and iOS; Metal for macOS and iOS; Vulkan 1.0 for Android, Linux, macOS, Windows; WebGPU for Android, Linux, macOS, Windows; native C++ API on all platforms, Java/JNI API on Android; iOS 11.0+; "Filament on iOS is largely the same as native rendering with C++" (pass a `CAMetalLayer`); on macOS pass an `NSView` — [Filament README](https://github.com/google/filament/blob/main/README.md)
- Features (README): clear coat, "Approximated translucent (subsurface) materials", cloth/fabric/sheen shading, IBL (runtime prefiltering via `libiblprefilter`), cascaded shadows, EVSM/PCSS/DPCF/PCF, contact shadows, SSAO, screen-space reflections/refraction, HDR bloom, depth-of-field bokeh, colour grading, TAA/FXAA/MSAA, glTF 2.0 with morph animation — [Filament README](https://github.com/google/filament/blob/main/README.md)
- Morph targets: "Standard morphing supports up to `CONFIG_MAX_MORPH_TARGET_COUNT` morph targets"; legacy morphing "only supports up to 4 morph targets and will be deprecated"; `setMorphWeights(instance, weights, count)` "can be called on a per-frame basis" — [RenderableManager.h](https://github.com/google/filament/blob/main/filament/include/filament/RenderableManager.h). `constexpr size_t CONFIG_MAX_MORPH_TARGET_COUNT = 256;` (and `CONFIG_MAX_BONE_COUNT = 256`) — [EngineEnums.h](https://github.com/google/filament/blob/main/libs/filabridge/include/private/filament/EngineEnums.h)
- Runtime morph data API: `MorphTargetBuffer::Builder().vertexCount(n).count(k).withPositions().withTangents()`, then `setPositionsAt(engine, targetIndex, float3*/float4*, count)` and `setTangentsAt(...)`; "Filament automatically applies morphing in the vertex shader"; custom-attribute morphing (UVs, colours) is manual — [MorphTargetBuffer.h](https://github.com/google/filament/blob/main/filament/include/filament/MorphTargetBuffer.h)
- Materials guide: shading models are lit, subsurface, cloth, unlit, specularGlossiness; subsurface model inputs are `thickness` (default 0.5), `subsurfacePower` (default 12.234) and `subsurfaceColor`; cloth has `sheenColor` and `subsurfaceColor`; the lit model has clear coat, sheen, anisotropy, transmission/refraction (`ior`, `absorption`, `thickness`, `dispersion`); on mobile `specularAmbientOcclusion` defaults to `none` and default float precision is `medium`. **The "Subsurface model" chapter of the guide currently contains only empty headings (Thickness / Subsurface color / Subsurface power).** — [Filament Materials Guide](https://google.github.io/filament/Materials.md.html)
- Binary sizes of v1.81.0 release artefacts: `filament-android.aar` 5.2 MB, `gltfio-android.aar` 5.6 MB, `filament-utils-android.aar` 1.2 MB, `filamat-android.aar` (runtime material compiler; optional) 13.3 MB; the sample glTF viewer APK is 36.5 MB; iOS static-library archive 32.2 MB; macOS archive 45.6 MB — [google/filament releases](https://github.com/google/filament/releases)
- Integration: Android via Maven Central `com.google.android.filament:filament-android:1.81.0` (+ `gltfio-android`, `filament-utils-android`); render to a `SurfaceView`/`TextureView` through `UiHelper`; iOS via CocoaPods — [Filament README](https://github.com/google/filament/blob/main/README.md)
- SceneView (Compose wrapper over Filament): v4.78.0 released 30 Nov 2026, Apache-2.0, pushed 2 Dec 2026; README describes "Declarative 3D & AR for Jetpack Compose (Filament + ARCore), Web & Compose Multiplatform" with artefacts `io.github.sceneview:sceneview:4.78.0`; the Compose Multiplatform viewer targets Android and desktop — [sceneview/sceneview](https://github.com/sceneview/sceneview)

### Inferences
- Runtime avatar creation maps directly onto Filament: `VertexBuffer`/`IndexBuffer` from arrays, a `MorphTargetBuffer` with 52 targets × 30k vertices (well under the 256 limit), a `Texture` from pixel data, per-frame `setMorphWeights`. Morphing is evaluated on the GPU in the vertex shader from a texture-backed buffer, so cost is independent of CPU speed and should be negligible for one head (reasoning; no benchmark found). All 52 targets are sampled regardless of weight unless the shader skips zero weights (not verified).
- Filament's built-in subsurface model is a cheap wrap/transmission approximation, not screen-space diffusion; realistic skin again requires a custom `.mat` (pre-integrated SSS LUT, dual specular) — but Filament materials are plain GLSL-like code compiled offline with `matc`, portable unchanged across Android (GLES/Vulkan), iOS/macOS (Metal). New `diffuseTransmission` (v1.81.0) helps thin areas such as ears.
- Cross-platform consistency is Filament's main strength for this project: the same material package, the same IBL (KTX), the same tone mapping/colour grading produce the same image on macOS, iOS and Android, and a macOS prototype can run the same C++/material code.
- For the existing code base: the Android prototypes already use SceneView/Filament, so nothing is thrown away there. On iOS the SceneKit renderer would be replaced by a Filament view; since Filament exposes only C++ on Apple platforms, a thin Objective-C++ (or Swift/C++ interop) wrapper around the handful of calls needed (create scene, upload mesh/morph targets/texture, set weights, render frame) must be written and maintained. I did not find an official Swift package or a maintained Swift wrapper in the sources read.
- Size impact is ~5–12 MB of AARs on Android (multi-ABI, compressed; per-device less) and a few MB of static libraries on iOS after dead-stripping — an order of magnitude below Unity/Unreal.

### Gaps
- No published Filament frame-time or thermal measurements for a morph-heavy realistic head on a named mid-range phone were found.
- No list of notable shipping apps rendering realistic avatars with Filament was found in this session (Google's own Android apps and the SceneView ecosystem use it, but I have no cited example of a realistic human avatar).
- Whether SceneView 4.x exposes `MorphTargetBuffer`/runtime geometry conveniently or whether one drops to raw Filament for that was not checked. The README text read mentions Android, Web and Compose Multiplatform (Android + desktop) only; no iOS/Swift target was seen in the portion read.
- Status of a Swift-friendly Filament distribution (SwiftPM) not verified; README mentions CocoaPods only.
- The frequent "recompiling materials is required" notes imply materials must be recompiled with each Filament upgrade; operational cost not quantified.

---

## 6. Apple RealityKit and SceneKit

### Takeaway
SceneKit was soft-deprecated at WWDC 2025 (maintenance mode, critical bug fixes only, no hard-deprecation date); Apple directs long-lived projects to RealityKit. RealityKit has had blend-shape weights since iOS 18/macOS 15 but, until the OS 27 generation, blend-shape targets essentially came from USD assets; the 2026 SDKs add a low-level deformation API and subsurface-scattering controls, which makes RealityKit materially more suitable for skin — but only on Apple platforms and only on the newest OS.

### Cited Findings
SceneKit status
- Apple's migration article states SceneKit is soft-deprecated: existing apps continue to work and no immediate action is required; projects with a long-term outlook should move to RealityKit (snippet; page body could not be rendered by the fetch tool) — [Apple: Bringing your SceneKit projects to RealityKit](https://developer.apple.com/documentation/realitykit/bringing-your-scenekit-projects-to-realitykit)
- WWDC25 session 288 "Bring your SceneKit project to RealityKit" explains what the deprecation means and ports a sample game — [WWDC25 session 288](https://developer.apple.com/videos/play/wwdc2025/288/)
- Apple staff on the forums: SceneKit is in maintenance mode and will only receive major bug fixes; no plans for a hard deprecation at this time; no removal date given — [Apple Developer Forums 795520](https://developer.apple.com/forums/thread/795520)

RealityKit blend shapes and runtime meshes
- `BlendShapeWeightsComponent`: "A component that provides access to the current weights associated with all blend shape meshes on an entity"; availability **iOS 18.0, iPadOS 18.0, macOS 15.0, Mac Catalyst 18.0, visionOS 2.0, tvOS 26.0**; created from a `BlendShapeWeightsMapping`; weights set through `weightSets[i].weights` — [Apple docs: BlendShapeWeightsComponent](https://developer.apple.com/documentation/realitykit/blendshapeweightscomponent)
- June 2024 (iOS 18 generation) additions: `LowLevelMesh` "to efficiently bring your mesh data to RealityKit, including custom vertex attributes, formats, and layouts"; `BlendShapeWeightsComponent`; `TextureResource(from:)` for custom texture data; `CustomMaterial.Program`; clearcoat normal on custom materials; cube textures from equirectangular images — [Apple docs: RealityKit updates](https://developer.apple.com/documentation/updates/realitykit)
- Apple forum guidance for blend shapes is to author them in a USD file, load it as a `ModelEntity` and drive `BlendShapeWeightsComponent` — [Apple Developer Forums 766484](https://developer.apple.com/forums/thread/766484). `MeshDescriptor` documents positions, normals, texture coordinates and primitives; no blend-shape target input was found there — [Apple docs: MeshDescriptor](https://developer.apple.com/documentation/realitykit/meshdescriptor)
- New in the 2026 SDKs: `LowLevelDeformation` — "An object that encodes blend-shape, skinning, and renormalization passes into a Metal compute command encoder", with `blendShape`, `skinning` and `renormalization` buffer accessors and `encode(into: MTLComputeCommandEncoder)`; availability listed as **iOS 27.0, iPadOS 27.0, tvOS 27.0, visionOS 27.0** (macOS is not listed in that page's availability metadata) — [Apple docs: LowLevelDeformation](https://developer.apple.com/documentation/realitykit/lowleveldeformation)

Materials, lighting, post-processing
- `PhysicallyBasedMaterial` (iOS 15+, macOS 12+) has clearcoat (+roughness, +normal), sheen, anisotropy, specular, bent normal/specular occlusion, and a "Configuring subsurface scattering" group: `subsurfaceColor`, `subsurfaceWeight`, `subsurfaceRadius`, `subsurfaceRadiusScale`, `subsurfaceScatterAnisotropy` — [Apple docs: PhysicallyBasedMaterial](https://developer.apple.com/documentation/realitykit/physicallybasedmaterial)
- `LitLightingModel` — "Configuration for RealityKit's physically based lighting model" with `isSubsurfaceScatteringEnabled`, `isClearcoatEnabled`, `isMultiscatteringEnabled`, `isBentNormalEnabled`, selectable diffuse/specular models; availability **iOS 27.0, iPadOS 27.0, macOS 27.0, tvOS 27.0, visionOS 27.0** — [Apple docs: LitLightingModel](https://developer.apple.com/documentation/realitykit/litlightingmodel)
- Apple's materials documentation index includes an article "Rendering high-fidelity characters" (summary: avoiding flat, dull skin) (snippet only) — [Apple docs: Materials and shaders](https://developer.apple.com/documentation/RealityKit/scene-content-materials-and-shaders)
- June 2025 (OS 26 generation): post-processing via `RealityViewPostProcessEffect` / `PostProcessEffectContext`; entities loadable from `Data`; AVIF textures — [Apple docs: RealityKit updates](https://developer.apple.com/documentation/updates/realitykit)
- June 2024: dynamic lights and shadows components (`PointLightComponent`, `DirectionalLightComponent`, `SpotLightComponent`, `DynamicLightShadowComponent`), `EnvironmentLightingConfigurationComponent` — [Apple docs: RealityKit updates](https://developer.apple.com/documentation/updates/realitykit)

### Inferences
- On iOS 18–26 there is no documented API to attach programmatic blend-shape targets to a `MeshResource`. The practical runtime paths are: (a) write a USD(Z) with blend shapes on device and load it, or (b) blend on the CPU/own Metal compute and rewrite `LowLevelMesh` vertex buffers each frame (30k vertices × active shapes is cheap on Apple silicon). `LowLevelDeformation` (OS 27) appears to be Apple's answer for option (b) done properly on the GPU. The exact way blend-shape targets enter RealityKit from arrays on each OS version needs a hands-on test.
- The subsurface-scattering group on `PhysicallyBasedMaterial` and `LitLightingModel` (OS 27) indicate that built-in skin SSS is new in the 2026 OS releases; per-property availability of the subsurface properties was not read, but `LitLightingModel` itself is OS 27-only. Requiring iOS 27 in an app shipped in 2027 excludes a large share of devices.
- RealityKit is Apple-only: adopting it means two renderers (RealityKit on iOS/macOS, Filament or other on Android), two material/lighting set-ups to keep visually matched, and no shared rendering code. It does give the macOS prototype for free.
- SceneKit (existing code): `SCNGeometry` from arrays + `SCNMorpher` + PBR materials + shader modifiers + `SCNTechnique` still work on current OSes and are the fastest route for the macOS/iOS prototype (background knowledge of the API; the project already uses it). The risk is strategic (no new features, eventual removal) rather than immediate. SceneKit has no built-in SSS; skin tricks go through shader modifiers.
- Migration cost SceneKit → RealityKit is moderate for this app (one mesh, one morpher, few materials) but the blend-shape creation path is the uncertain part.

### Gaps
- The body of Apple's SceneKit migration article and the WWDC25 session transcript could not be read by the fetch tool; exact wording/OS versions of the deprecation (iOS 26 SDK marking) come from snippets and forum answers.
- No "June 2026" section was present on the RealityKit updates page as fetched, so the WWDC 2026 feature list (LowLevelDeformation, LitLightingModel, subsurface properties) is reconstructed from individual symbol pages; details such as macOS availability of `LowLevelDeformation` and per-property availability of the subsurface settings are unverified.
- Whether `ShaderGraphMaterial`/MaterialX subsurface inputs render on iOS/macOS is an open, unanswered forum question ([Apple Developer Forums 732307](https://developers.apple.com/forums/thread/732307)).
- No performance or shipping-app data for RealityKit realistic avatars on iPhone was collected (Apple's own Personas are visionOS system features, not a RealityKit sample).
- RealityKit offscreen rendering for video export (`RealityRenderer`) was not researched in this session.

---

## 7. Unreal Engine on mobile and MetaHuman

### Takeaway
Since UE 5.6 (June 2025) MetaHuman characters are covered by the standard Unreal EULA and may be used in other engines such as Unity or Godot without the 5% royalty, but the project's avatars are generated from user photos, so MetaHuman assets are only relevant as reference/topology, not as a runtime solution. Unreal itself is a poor fit: large binaries (tens to >100 MB for an empty Android project in forum reports), MetaHuman shaders need heavy rework for mobile, and no evidence was found of a supported "Unreal as a library" embedding for native apps.

### Cited Findings
- June 2025 licence change: MetaHuman left early access with UE 5.6; characters and clothing "can also now be sold on online marketplaces, or used in commercial projects created with other DCC apps or game engines"; because MetaHuman characters and animations are classed as "non-engine products" they can be used in games made in Unity or Godot "without incurring the 5% cut" (snippet; article returned 403 on direct fetch) — [CG Channel, 4 Jun 2025](https://www.cgchannel.com/2025/06/you-can-now-sell-metahumans-or-use-them-in-unity-or-godot/)
- Secondary summary (5 Jun 2025): toolkit "now obeys the standard Unreal Engine EULA"; under USD 1 million revenue it is free; larger studios need a USD 1,850 per-seat annual licence; "no 5 % revenue cut applies when you export characters to other engines"; AI animation allowed but "feeding MetaHumans back into training data is off-limits" — [Digital Production](https://digitalproduction.com/2025/06/05/metahumans-graduate-ready-for-unity-godot-and-the-fab-cash-register/)
- Epic's licence page (snippet only; page requires login): MetaHuman is included in the standard Unreal Engine licence, free under USD 1 million revenue, standard terms above; "MetaHumans can be used with any engine or creative software" — [metahuman.com/license](https://www.metahuman.com/license)
- Mobile rendering of MetaHumans: Epic's MetaHuman docs include console-variable/scalability examples for iOS and Android in the sample project — [Epic docs: Requirements and configuration settings for MetaHumans](https://dev.epicgames.com/documentation/metahuman/requirements-and-configuration-settings-for-metahumans-in-unreal-engine); a forum answer says real-time MetaHuman rendering on phones "should be possible, but it will require setting up the Rendering Settings to support Mobile Devices, and the Shaders themselves may need to be tweaked quite a bit" — [Unreal forums 1198609](https://forums.unrealengine.com/t/real-time-metahuman-rendering-on-mobile-devices-ios-android/1198609)
- App size (forum reports, mostly UE4-era to early UE5): empty or near-empty Android projects reported between ~25 MB APK (+19 MB OBB) and ~140 MB; ~38.5 MB of a blank APK was engine code in one measurement; ~85% of another APK was `libUnreal.so` — [Unreal forums: minimum APK size](https://forums.unrealengine.com/t/what-is-the-minimum-size-one-can-achieve-for-android-apk/296898); [Why an empty project weights about 200MB](https://forums.unrealengine.com/t/why-an-empty-project-weights-about-200mb/474322); [How can I get a smaller Android apk](https://forums.unrealengine.com/t/how-can-i-get-a-smaller-android-apk/522934); Epic maintains a guide on reducing Android binary size — [Epic docs: Reducing Android binary size](https://dev.epicgames.com/documentation/unreal-engine/reducing-android-binary-size-in-unreal-engine-projects?lang=en-US)
- MetaHuman 5.7/5.8 release notes cover Linux/macOS support and Live Link Face updates; they do not mention mobile runtime rendering changes — [MetaHuman 5.7 release notes](https://dev.epicgames.com/documentation/metahuman/metahuman-5-7-release-notes); [MetaHuman 5.8 release notes](https://dev.epicgames.com/documentation/metahuman/metahuman-5-8-release-notes-in-unreal-engine)

### Inferences
- MetaHuman is a fixed-asset pipeline (MetaHuman Creator → UE asset with a DNA rig of hundreds of joints/correctives). It does not address "mesh, blendshapes and texture computed on device from photos"; using Unreal would still require building a procedural/dynamic mesh with morph targets at runtime, which is far less convenient in Unreal than in Unity or Filament (background knowledge; not researched here).
- MetaHuman-quality rendering (multi-layer skin, eye refraction, strand hair) is designed for desktop/console; on mid-range Android only the lowest LODs with simplified materials are plausible, per the forum answer above.
- Under the UE EULA a non-game app pays no 5% royalty in many cases, but seat licensing (USD 1,850/seat/year above USD 1M revenue) applies; this was read from a secondary source only.

### Gaps
- Epic's primary EULA/FAQ text could not be fetched (403/login). The USD 1,850 seat price and the exact wording on runtime use in other engines and on AI restrictions are from secondary sources.
- No current (UE 5.6–5.8) official minimum APK/IPA size, and no documentation of embedding Unreal as a view/library in a native Swift/Kotlin app, was found. Lack of a supported embedding path is my understanding but is unconfirmed.
- No measured MetaHuman fps on mid-range Android found.

---

## 8. Godot 4.x

### Takeaway
Godot (4.7.2 stable, Aug 2026) is free and now embeddable (LibGodot landed in 4.6; SwiftGodotKit embeds it in SwiftUI on iOS/macOS; an Android library AAR exists), but its Mobile renderer — the one meant for phones — has no subsurface scattering, no SSAO and no SSR, so realistic skin would again be a hand-written shader on a much larger runtime than Filament.

### Cited Findings
- Latest stable releases: 4.7-stable on 18 Jun 2026, 4.7.1 on 14 Jul 2026, **4.7.2-stable on 18 Aug 2026** — [godotengine/godot releases](https://github.com/godotengine/godot/releases)
- Renderer feature tables (Godot 4.7 docs): **subsurface scattering — Forward+ yes, Mobile no, Compatibility no**; SSAO — Forward+ yes, Mobile no, Compatibility yes; SSR — Forward+ only; glow — all three; depth-of-field — Forward+ and Mobile; TAA — Forward+ only; MSAA 3D — all; FXAA — Forward+ and Mobile. Forward+ and Mobile use the RenderingDevice back ends (Vulkan, Direct3D 12, Metal); Compatibility uses OpenGL. Mobile is the default on mobile platforms; Forward+ on mobile is "supported, but poorly optimized". Mobile renderer limits: 8 omni/spot lights per mesh, 8 reflection probes per mesh — [Godot docs: Renderers](https://docs.godotengine.org/en/stable/tutorials/rendering/renderers.html)
- Embedding: the initial LibGodot (engine built as a standalone library) was a headline feature of Godot 4.6 (snippet) — [Godot 4.6 dev snapshot](https://godotengine.org/article/dev-snapshot-godot-4-6-dev-2/); official docs describe a Godot Android library AAR on Maven Central that can embed the engine as an Android view — [Godot 4.6 docs: Godot Android library](https://docs.godotengine.org/en/4.6/tutorials/platform/android/android_library.html)
- SwiftGodotKit (MIT, pushed 20 Oct 2026): "a way of embedding Godot into an existing Swift application … based on the Godot 4.7 `libgodot` patches"; suited "to be embedded into an existing iOS and Mac app, and allows either a full game to be displayed, or individual parts in an app"; includes a SwiftUI sample for macOS and iOS with two-way calls — [migueldeicaza/SwiftGodotKit](https://github.com/migueldeicaza/SwiftGodotKit)
- Still in progress: a GodotCon Amsterdam 2026 talk lists pending patches for restart support and embedding Godot UI in host apps across macOS/iOS/Windows/Linux/Android — [GodotCon Amsterdam 2026 talk](https://talks.godotengine.org/godotcon-ams-2026/talk/DQXZZC/); an open proposal notes LibGodot lacks a standard way to hand the engine a native window/surface before boot — [godot-proposals #14435](https://github.com/godotengine/godot-proposals/issues/14435)
- Godot docs' general mobile guidance: tile-based GPUs are sensitive to vertex concentration in small screen areas; use the simplest shaders you can afford — [Godot docs: GPU optimization (4.6)](https://docs.godotengine.org/en/4.6/tutorials/performance/gpu_optimization.html)

### Inferences
- Runtime mesh creation with blend shapes is available in Godot through `ArrayMesh.add_surface_from_arrays(..., blend_shapes)` / `SurfaceTool` (background knowledge, not verified here), so the hard requirement is met in principle.
- For skin, Godot's Mobile renderer offers less than Filament (no SSS, no SSAO) while adding a full game-engine runtime (tens of MB) and a young embedding story. It has no advantage over Filament for this single-mesh use case, and less tooling/asset ecosystem than Unity.

### Gaps
- Godot's MIT licence is well known but was not re-read in this session.
- No data found on Godot blend-shape count limits or per-frame cost on mobile, nor on exported app size for 4.7 on iOS/Android.
- Whether the SwiftGodotKit "new" branch requires patched Godot builds beyond stock 4.7, and its production readiness, were not verified.

---

## 9. Other options (custom Metal/Vulkan, Bevy/wgpu, Three.js/Babylon.js in a WebView)

### Takeaway
None of these was researched in depth; they are noted for completeness. A custom Metal + Vulkan renderer gives full control at the cost of two code bases; Bevy/wgpu and WebView engines can do morph targets but bring ecosystem or performance/recording constraints.

### Cited Findings
- Bevy (Rust, Apache-2.0 per GitHub metadata, very active — pushed 2 Dec 2026, ~50k stars) has morph-target support in its mesh pipeline (commit referenced in search results) — [bevyengine/bevy](https://github.com/bevyengine/bevy); [morph-target commit](https://github.com/bevyengine/bevy/commit/c6170d48f91357b5ed8ebb167b33d3cfa9688a6d)
- Filament itself ships a WebGPU back end for Android, Linux, macOS and Windows and a WASM build — [Filament README](https://github.com/google/filament/blob/main/README.md)
- glTF runtimes may limit simultaneous active morph targets; older three.js paths supported "4 position + 4 normals or 8 positions" at once (historical) — [KhronosGroup/glTF issue 1675](https://github.com/KhronosGroup/glTF/issues/1675); [three.js forum thread](https://discourse.threejs.org/t/limit-8-blendshapes-on-the-fbxloader/3906)

### Inferences
- Custom Metal (iOS/macOS) + Vulkan (Android): one draw call, a morph compute/vertex pass, a skin shader and an IBL lookup are a small renderer; the cost is duplicating shaders and lighting in two APIs and keeping looks matched — exactly what Filament already solves.
- WebView + Three.js/Babylon.js: one code base everywhere and modern three.js uses a morph-target texture so 52 targets are fine (background knowledge), but frame pacing, memory, thermal behaviour and exact-frame video export inside a WebView are weaker than native, and passing large arrays across the JS bridge is awkward.
- Bevy/wgpu: technically capable and cross-platform but mobile embedding in native apps and a skin-quality material stack would be self-built; highest risk for a small team.

### Gaps
- No research was done on current three.js/Babylon.js WebGPU-in-WebView support on iOS/Android as of late 2026, nor on Bevy's mobile maturity; treat this section as pointers only.

---

## 10. Cross-platform consistency and macOS prototyping

### Takeaway
Only single-renderer options give the same look on iOS and Android from one material/lighting set-up: Filament and Unity (URP) are the two realistic ones (Godot and Unreal also qualify technically). The existing split — SceneKit on iOS, Filament on Android — is the one configuration that guarantees two looks to maintain.

### Cited Findings
- Filament runs the same engine and material system on Android (GLES/Vulkan), iOS (Metal) and macOS (Metal/GL/Vulkan) — [Filament README](https://github.com/google/filament/blob/main/README.md)
- Unity URP supports Metal, Vulkan, OpenGL ES 3.0+ — [URP requirements (6000.6)](https://docs.unity.com/en-us/engine/6000.6/manual/render-pipelines/universal-render-pipeline/requirements.md); but Unity as a Library is not offered on macOS — [Unity 6.3 manual: UaaL](https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/cross-platform-features/unityasa-library)
- RealityKit and SceneKit are Apple frameworks; SceneKit is soft-deprecated — [Apple Developer Forums 795520](https://developer.apple.com/forums/thread/795520)
- Godot's Forward+/Mobile renderers use Vulkan/Metal/D3D12 back ends across platforms — [Godot docs: Renderers](https://docs.godotengine.org/en/stable/tutorials/rendering/renderers.html)

### Inferences
What adopting each option means for the existing code (native SwiftUI + SceneKit iOS app; small Android SceneView/Filament prototypes):
- **Filament everywhere**: Android prototypes carry over. iOS/macOS: replace the SceneKit view with a `CAMetalLayer`-backed Filament view behind an ObjC++/C++-interop wrapper; SwiftUI app shell, audio, ML and avatar-generation code stay native. One set of `.mat` materials and one IBL for all three platforms; macOS prototype runs the same renderer. Smallest size/heat footprint. Most rendering work is writing the skin/eye materials.
- **Unity (URP)**: either (a) make the avatar screen a Unity scene embedded via UaaL — full-screen-only officially, bridge needed for arrays, +tens of MB, 80–180 MB retained memory, no macOS UaaL; or (b) rewrite the app as a Unity app (C# UI or native overlays), discarding SwiftUI/Compose shells. The Android Filament prototypes and iOS SceneKit code are both discarded. Gains: editor, Shader Graph, asset-store skin/eye shaders, Sentis, one C# code base for mesh building. Skin quality is still custom work because URP lacks SSS.
- **Stay SceneKit (iOS/macOS) + Filament (Android)**: zero migration now; two renderers and two looks; SceneKit strategic risk.
- **RealityKit (iOS/macOS) + Filament (Android)**: modern Apple path, built-in SSS only on OS 27; still two renderers; blend-shape-from-arrays path unproven before OS 27.
- **Godot / Unreal**: full replacement of both code bases with weaker fit (see sections 7–8).

### Gaps
- No side-by-side image comparison or colour-management study across engines was found; "same look" for Filament/Unity is based on them being single renderers with identical materials, not on a measured comparison (tone-mapping, sRGB and HDR display handling can still differ by platform).

---

## 11. Offline/video export at exact frame timing

### Takeaway
No engine provides a ready-made, free, exact-frame-time mobile video exporter with audio; in every option the robust design is the same — step the animation with a fixed timestep, render each frame offscreen, and feed frames plus the audio track to the platform encoder (AVAssetWriter on iOS/macOS, MediaCodec + MediaMuxer on Android). Native renderers (Filament, SceneKit, RealityKit, custom) make this simpler than Unity, whose Recorder is editor-only.

### Cited Findings
- Unity Recorder: "designed to work only in the Unity Editor in Play mode"; "It does not work in standalone Unity Players or builds" — [Unity Recorder 5.1 manual](https://docs.unity3d.com/Packages/com.unity.recorder@5.1/manual/index.html)
- Unity runtime alternatives: NatCorder has been discontinued and succeeded by VideoKit (Android API 24+, iOS 14+; commercial) — [natmlx/natcorder](https://github.com/natmlx/natcorder); [natmlx/videokit](https://www.github.com/natmlx/videokit); Asset Store recorders exist (e.g., "Video Capture – Cross-Platform Recorder" with H.264/HEVC on Android/iOS) — [Asset Store listing](https://assetstore.unity.com/packages/tools/video/video-capture-cross-platform-recorder-258491); Unity forum users describe hand-rolled plug-ins (ReplayKit on iOS, MediaRecorder on Android) and note that "recording frames is easy enough but encoding to a video is terribly complex in Unity" — [Unity Discussions 944760](https://discussions.unity.com/t/unity-2023-working-runtime-screen-recording-solutions/944760); [Unity Discussions 757026](https://discussions.unity.com/t/best-video-recording-solution-for-mobile-cross-plat/757026)
- Filament: v1.77.1 "Metal: adds support for external image handles" (relevant for sharing textures with AVFoundation pipelines) — [google/filament releases](https://github.com/google/filament/releases)
- RealityKit post-processing hooks exist since June 2025 (`RealityViewPostProcessEffect`) — [Apple docs: RealityKit updates](https://developer.apple.com/documentation/updates/realitykit)

### Inferences
- **Filament**: Android — create a second `SwapChain` on the `Surface` returned by `MediaCodec.createInputSurface()` and render each frame into it with an explicit presentation timestamp; iOS/macOS — render into a `CVPixelBuffer`-backed Metal texture (or `readPixels`) and append to `AVAssetWriterInputPixelBufferAdaptor`. Because the app owns the render loop, weights for frame *n* are evaluated at exactly *n*/fps and audio is muxed separately; rendering can be faster or slower than real time. (Filament's ability to create swap chains from an Android `Surface` and headless swap chains is background knowledge, not re-verified here.)
- **SceneKit**: `SCNRenderer.render(atTime:…)` into a Metal texture plus `AVAssetWriter` gives exact-time offline rendering (background knowledge; existing-code path). **RealityKit**: an offscreen `RealityRenderer` path exists (background knowledge; not verified this session).
- **Unity**: set `Time.captureFramerate` for deterministic stepping, render to a `RenderTexture`, then pass the native texture pointer (zero-copy) or `AsyncGPUReadback` pixels to a custom native plug-in wrapping AVAssetWriter/MediaCodec; audio must be muxed from the source file rather than captured from Unity's mixer for exact sync. This is two native plug-ins to write/maintain or a paid asset (VideoKit etc.). ReplayKit/MediaProjection-style screen recorders are real-time screen captures and do not give exact frame timing.
- **Godot**: Movie Maker mode is a desktop/editor-oriented feature (background knowledge); mobile runtime export would again need native encoder plug-ins. **Unreal**: Movie Render Queue is editor/desktop; same conclusion.
- Thermal note: offline export can run below real time and at lower resolution, which is gentler than sustaining 30 fps live while encoding.

### Gaps
- VideoKit current pricing/licence and whether it supports offline (non-real-time) frame commits were not checked.
- No source was read for Godot/Unreal mobile runtime recording; statements above are background knowledge.
- No measurements of encode-while-render overhead on mid-range Android for any engine were found.

---

## 12. Reported performance numbers, app-size overheads and shipping apps

### Takeaway
Hard public numbers for this exact workload are scarce: the only solid quantitative facts are artefact sizes (Filament AARs 5–6 MB each), Unity's documented 80–180 MB retained memory after unload, and scattered forum size reports; no engine has a published benchmark of a 30k-vertex/52-blendshape realistic head on a mid-range Android phone, so a device spike is needed before committing.

### Cited Findings
- Filament 1.81.0 artefacts: `filament-android.aar` 5.2 MB, `gltfio-android.aar` 5.6 MB, `filament-utils-android.aar` 1.2 MB; sample glTF viewer APK 36.5 MB (includes sample assets and all ABIs) — [google/filament releases](https://github.com/google/filament/releases)
- Unity: 80–180 MB retained after UaaL unload — [Unity 6.3 manual: UaaL](https://docs.unity.com/en-us/engine/6000.3/manual/platform-specific/cross-platform-features/unityasa-library); empty iOS project "around 20MB in the App Store" (older doc) — [Unity 2021.1 iOS size doc](https://docs.unity3d.com/2021.1/Documentation/Manual/iphone-playerSizeOptimization.html); one project's `libil2cpp.so` 109.2 MB → 56.5 MB with "Smaller Builds" — [Unity Discussions 1603857](https://discussions.unity.com/t/libil2cpp-so-is-too-big/1603857); ~30–35 MB standalone Android build vs ~170 MB when embedded (single report, disputed cause) — [Unity Discussions 1608014](https://discussions.unity.com/t/issues-with-embedding-a-unity-game-on-the-native-platform/1608014)
- Unity blendshape cost scales with active shapes and instances (desktop profiling; VRChat guidance) — [gist](https://gist.github.com/d4rkc0d3r/f77c1e96d4aeefd0d1eaf13fb096a2de); [VRChat Developer Update](https://ask.vrchat.com/t/developer-update-28-august-2025/46531?page=5)
- Unreal: empty Android projects reported at ~25–140 MB; engine code ~38.5 MB of a blank APK — [Unreal forums](https://forums.unrealengine.com/t/why-an-empty-project-weights-about-200mb/474322)
- Meta Avatars (Unity, mobile-class GPU): up to 50 avatars on Quest with the mobile shader at reasonable render times — [Meta Avatars shader reference](https://developers.meta.com/horizon/documentation/unity/meta-avatars-shader-reference/)

### Inferences
Comparison summary for this use case (my synthesis of the sections above):

| Option | Runtime mesh + 52 blendshapes from arrays | Skin/eye out of the box on mobile | Same look iOS+Android | macOS prototype with same code | Embedding in SwiftUI/Compose | Size overhead (order of magnitude) | Licence/cost |
|---|---|---|---|---|---|---|---|
| Filament 1.81 | Yes (MorphTargetBuffer, ≤256 targets, GPU) | Approximate subsurface, clear coat, cloth; real skin = custom material | Yes | Yes (C++/Metal) | Native view; Kotlin API, C++ on Apple (wrapper needed) | ~5–12 MB | Apache-2.0, free |
| Unity 6.3 LTS/6.6 URP | Yes (Mesh API, AddBlendShapeFrame; GPU via compute on Vulkan/Metal) | No SSS/eye/hair in URP; custom or Asset Store shader | Yes | Yes as standalone player/editor; UaaL not on macOS | UaaL: full-screen only, single instance, 80–180 MB retained | tens of MB | Free ≤ USD 200k; Pro USD 2,310/seat/yr; no runtime fee |
| RealityKit | Weights since iOS 18; targets from USD, or LowLevelDeformation on OS 27 | SSS controls on OS 27 | No (Apple only) | Yes | Native `RealityView` | 0 (system) | Free, Apple only |
| SceneKit | Yes (existing code) | No SSS; shader modifiers | No (Apple only) | Yes | Native `SceneView`/`SCNView` | 0 (system) | Free; soft-deprecated since WWDC25 |
| Unreal 5.x | Possible but awkward | Best desktop skin; mobile needs heavy reduction | Yes | Yes | No supported path found | ~40–140 MB+ | Free < USD 1M; seat/royalty terms above |
| Godot 4.7 | Yes | Mobile renderer: no SSS/SSAO/SSR | Yes | Yes | LibGodot/SwiftGodotKit, Android AAR (young) | tens of MB (not measured) | Free (MIT, not re-verified) |

- For a single mesh the frame budget on a mid-range Android phone will be dominated by fragment shading (skin + eyes + post-processing at native resolution) and by any concurrent ML inference/encoding, not by 52 blendshapes, in any of these engines. Dynamic resolution and avoiding expensive post effects (SSAO/DoF/TAA) are the main levers for sustained 30 fps and heat. Engine baseline overhead (Unity's player loop, GC, scripting) matters more for heat/battery than for peak fps.
- Based on fit to requirements (runtime-built mesh, native app shells, size/heat, identical look across platforms, existing Android Filament code, no licence cost) Filament is the lowest-risk single renderer; Unity is the strongest alternative if editor tooling, Shader Graph authoring and Sentis in one C# code base are valued over app size, native UI integration and embedding constraints. Neither gives realistic skin for free on mobile.

### Gaps
- Shipping apps: I found no citable source in this session listing which engine specific realistic-avatar mobile apps use. Commonly stated but **unverified here**: several avatar/companion apps (e.g., Zepeto, Replika, Genies) are Unity-based, and Google uses Filament in its own Android apps. The report writer should either verify or omit these.
- No public benchmark (fps, memory, temperature over several minutes) for any of the engines on a named mid-range Android SoC with this workload. A two-day spike rendering the same 30k/52-shape head with a pre-integrated skin shader in Filament and Unity URP on the target phone is the only reliable way to obtain it.
- Cold-start/load-time numbers for Unity (embedded) vs Filament vs system frameworks were not found.
