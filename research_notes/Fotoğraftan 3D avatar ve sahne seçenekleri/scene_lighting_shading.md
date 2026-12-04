# Scene, lighting and shading techniques for a realistic real-time head avatar on mobile (state as of December 2026)

Researcher notes. Research date: 2026-12-02. Engine versions seen in sources: Unity 6.0–6.6 docs (6000.0–6000.6), Unreal Engine 5.6–5.8 forum/doc pages, Filament materials guide (current `main`), RealityKit docs (copyright 2026). Anything older is dated inline.

Reading rule for this file: every bullet under "Cited Findings" carries a source. Statements I know from background but could not verify against a fetched source in this session are listed under "Gaps" and prefixed "Unverified background:". Rankings and recommendations are under "Inferences".

---

## Overall objective: which techniques improve perceived realism most per unit of mobile GPU cost (ranking)

### Takeaway
For a single ~30k-vertex head with a partly lit-in 2K photo texture and no hair, the cheap wins are lighting consistency (IBL that matches the backdrop + one soft key), a correct tone-mapping/grade/camera chain, baked AO, eyes with a clean catchlight, and a pre-integrated (LUT) skin term; screen-space SSS, SSAO, TAA and bokeh DoF are the expensive items with the least pay-off for this asset. No source gives measured millisecond costs for these effects on a named mid-range phone, so the ranking below is an inference, not a measurement.

### Cited Findings
- Pre-integrated skin shading needs only curvature plus a LUT lookup in the pixel shader, which is why it is treated as the low-cost skin option compared with screen-space and texture-space diffusion (comparison talk from a Unity user group, 2022). — [Unity Asset Store listing describing the curvature+LUT method](https://assetstore.unity.com/packages/vfx/shaders/pre-integrated-subsurface-scattering-sss-skin-shader-urp-296186); [Penner SIGGRAPH 2011 deck](https://www.slideshare.net/slideshow/penner-preintegrated-skin-rendering-siggraph-2011-advances-in-realtime-rendering-course/13966747)
- Unity's URP docs say SSAO may perform poorly on mobile/untethered tile-based GPUs because it needs several passes, and recommend disabling it there; the same page says tile-based GPUs handle MSAA well and that 2x MSAA is a good quality/performance balance. — [Unity Manual, URP untethered-device optimization](https://docs.unity3d.com/Manual/urp/xr-untethered-device-optimization.html)
- Filament defaults its materials to `quality: low` on mobile, `specularAmbientOcclusion: none` on mobile (`simple` on desktop) and `multiBounceAmbientOcclusion: false` on mobile (`true` on desktop), i.e. the engine itself strips these refinements for mobile cost. — [Filament Materials guide](https://google.github.io/filament/Materials.md.html)
- Occlusion is called out as crucial for both eyes and skin once physically based HDR light probes are used (Jimenez & von der Pahlen, Activision, "Next-Generation Character Rendering", GDC 2013; seen via a mirror of the slides). — [Scribd mirror of the slides](https://www.scribd.com/document/438787655/Next-Gen-Character-Rendering)
- Perception research on CG faces: degree of realism is a poor predictor of appeal or eeriness; render styles between highly realistic and highly abstract were rated least appealing; material/texture strongly influences appeal. — [McDonnell et al. 2012 "Render me Real?" (SIGGRAPH archive entry)](https://history.siggraph.org/?p=110570); [Zell et al. 2015 record](https://pub.uni-bielefeld.de/record/2772349); [Zell et al. SIGGRAPH Asia 2015 slides](https://cg.cs.tu-dortmund.de/downloads/publications/2015/sigasia2015-slides.pdf)

### Inferences
Ranking for exactly this asset (single mesh, partially de-lit 2K face texture, approximate geometry, no hair). "Cost" is qualitative: none = authoring/setup only; low = a few ALU/one texture fetch in the forward pass; medium = one extra full-screen or half-res pass; high = multiple full-screen passes or extra render targets.

| Rank | Technique | Realism impact here | Mobile cost | Notes |
|---|---|---|---|---|
| 1 | Scene lighting that agrees with the backdrop and with the lighting baked into the texture (HDRI IBL rotated/tinted to match, one soft key on the same side as the baked key) | Very high | None–low | Biggest single lever when albedo is not clean; avoids "double lighting" |
| 2 | Tone mapper + exposure + grade shared by avatar and background; neutral rather than contrasty filmic for skin | Very high | Low (one LUT in the final blit) | See post-processing section |
| 3 | Eyes: wet specular catchlight, limbal darkening, lid shadow/AO over the eyeball | Very high | Low | Even without separate cornea mesh; see eyes section |
| 4 | Baked AO (and bent normals if available) in texture/vertex data, applied to IBL | High | None at runtime | Replaces SSAO, which Unity advises disabling on tile-based GPUs |
| 5 | Pre-integrated skin diffuse (Penner LUT) or wrap/tinted diffuse; skin specular with sensible F0 and roughness, optional second lobe | High | Low | Softens terminator and reddens shadow edge; masks geometric error |
| 6 | Camera: 50–85 mm-equivalent FOV at realistic subject distance, slight background blur done on the plate, not as a runtime DoF pass | High | None (pre-blurred plate) | Runtime DoF only needed for 3D rooms |
| 7 | MSAA 2x/4x on the forward pass | Medium–high | Low on tilers when resolved on-tile | Preferred over TAA for a mostly static talking head |
| 8 | Soft key shadow (one small shadow map on the head only) + contact/AO "blob" on shoulders | Medium | Low–medium | Nose/chin shadow sells form |
| 9 | Mouth interior: darkening by jaw opening, teeth AO, slightly warm tint | Medium | None–low | Very visible in a talking head |
| 10 | Film grain, vignette, slight bloom on highlights | Medium (integration glue) | Low (grain/vignette), medium (bloom) | Grain applied over both avatar and plate unifies them |
| 11 | Thin-region transmission (ears/nostrils) via thickness map | Low–medium | Low | Only with back/rim light |
| 12 | Screen-space/separable SSS, Burley diffusion | Low for this asset | High (extra MRT + 2 blur passes) | Detail in a 2K photo texture is already slightly blurred by capture |
| 13 | SSAO, TAA, bokeh DoF, screen-space refraction for cornea | Low–medium | Medium–high | Use only on high tier/macOS |

- Because the texture is photo-derived only in the face region and the mesh is only approximately the person, techniques that add crisp, physically exact detail (sharp specular micro-detail, strong SSS contrast, hard key light) expose the mismatch; soft, large-source lighting and mild diffusion hide it. This follows from the perception findings that mismatched realism levels and "in-between" renders are rated worst.

### Gaps
- No source found with measured frame times (ms) for pre-integrated skin, SSS blur, SSAO, bloom, DoF or TAA on a named Adreno 6xx/7xx or Mali-G6x/G7x device, or on recent iPhones. Unity and Arm docs give qualitative guidance only. Must be profiled on device.
- Unverified background: at 1080p a full-screen bilinear blit on mid-range mobile GPUs is commonly budgeted at roughly 0.5–1 ms; I could not confirm a citable figure.

---

## Skin shading on mobile: SSS approximations, cost, and what engines ship

### Takeaway
On mobile forward renderers the practical skin models are pre-integrated (curvature LUT) shading and wrap/tinted diffuse, optionally with a thickness-based transmission term; separable screen-space SSS exists for Unity 6 URP as open source but needs extra render targets and two blur passes, and Unreal itself documents "Preintegrated Skin" as the cheaper model that mobile supports. Filament and RealityKit both expose a built-in subsurface parameter set; URP has no built-in skin model.

### Cited Findings
**Technique references**
- Texture-space diffusion (d'Eon & Luebke, GPU Gems 3 ch. 14, 2007): diffusion profile as a sum of Gaussians (four suffice for single-layer materials, six for the three-layer skin model); six irradiance textures each blurred separably with 7 taps (6 x 2 x 7 = 84 taps per texel); a stretch-correction texture; modified translucent shadow maps give transmission through thin regions such as ears. The authors state the full system uses most of a GeForce 8800 Ultra; no fps figure is given. — [GPU Gems 3, ch. 14](https://developer.nvidia.com/gpugems/gpugems3/part-iii-rendering/chapter-14-advanced-techniques-realistic-real-time-skin)
- Skin specular in the same chapter: Kelemen/Szirmay-Kalos BRDF (cheaper approximation of Torrance-Sparrow), Beckmann term precomputed into a texture, Schlick Fresnel with F0 = 0.028 (skin IOR 1.4), per-region roughness/intensity from Weyrich et al. 2006 measurements, white specular colour. — [GPU Gems 3, ch. 14](https://developer.nvidia.com/gpugems/gpugems3/part-iii-rendering/chapter-14-advanced-techniques-realistic-real-time-skin)
- Pre-integrated skin shading (Penner, SIGGRAPH 2011 Advances in Real-Time Rendering; GPU Pro 2 chapter by Penner & Borshukov, pp. 41–55): goal is a single simple pixel shader reading everything from textures; three parts — scattering from surface curvature (LUT indexed by N.L and curvature, curvature = 1/radius from derivatives), scattering on small detail (blurred normals per colour channel), and scattering in shadow falloff. — [Penner deck on SlideShare](https://www.slideshare.net/slideshow/penner-preintegrated-skin-rendering-siggraph-2011-advances-in-realtime-rendering-course/13966747); [Simon's Tech Blog summary](https://simonstechblog.blogspot.com/2015/02/pre-integrated-skin-shading.html)
- Implementation pitfalls: the LUT in the slides is in linear space and differs from the GPU Pro 2 one; the slide math has a small error in the integral bounds that also made it into the GPU Pro 2 sample code. — [Simon's Tech Blog](https://simonstechblog.blogspot.com/2015/02/pre-integrated-skin-shading.html); [Jon Moore, "Notes on Skin Shading" (2014)](https://jonmoore.squarespace.com/blog/2014/4/19/notes-on-skin-shading.html)
- The method was later extended to a deferred/screen-space variant (Chen, Lambert, Penner, "Pre-Integrated Deferred Subsurface Scattering"). — [SIGGRAPH history archive](https://history.siggraph.org/?p=91313)

**Unity URP**
- An open-source separable SSS implementation for Unity 6 URP exists (bentoBAUX, posted 2026-04-28, updated 2026-05-29): shader writes diffuse/specular/ambient to three colour targets, a RenderGraph ScriptableRenderPass after opaques blurs diffuse horizontally then vertically with a near+far Gaussian kernel (default 32 samples per side), then composites; includes an optional transmission term after Jimenez. Limitations: one global profile, needs a dedicated layer, fog not fully supported, mask artefacts in shadow. No performance or mobile data. Licence: no explicit code licence; site footer permits use with credit; post text is CC BY 4.0. — [bentoBAUX blog](https://bentobaux.github.io/posts/separable-subsurface-scattering-in-unity-6/)
- JohannesDeml "Unity Human Skin Shader PC" on GitHub uses post-process separable SSS, targets Unity 2021.3 forward rendering (not URP, PC-oriented). — [GitHub](https://github.com/JohannesDeml/Unity-Human-Skin-Shader-PC)
- Pre-integrated URP skin shaders found are paid Asset Store items, not open source: a "Pre-Integrated SSS Skin Shader (URP)" using a curvature map; Lux URP Essentials (pre-integrated skin after Penner); PIDI Skin and Eye Shaders 3 (claims mobile-to-PC support, URP edition, LTS Unity only). — [Asset Store: Pre-Integrated SSS Skin Shader URP](https://assetstore.unity.com/packages/vfx/shaders/pre-integrated-subsurface-scattering-sss-skin-shader-urp-296186); [Lux URP Essentials](https://assetstore-fallback.unity.com/packages/vfx/shaders/lux-urp-essentials-150355); [PIDI Skin and Eye Shaders 3](https://marketplace.unity.com/packages/vfx/shaders/pidi-skin-and-eye-shaders-3-team-edition-279423)
- Unity's Digital Human package (com.unity.demoteam.digital-human; Heretic/Enemies tech) provides skin, eye, teeth and hair shader graphs, a tearline pass that blurs the normal buffer, marker-driven eye and teeth occlusion, skin attachment; requirements are HDRP only (HDRP 10.9+; new eye/skin graphs need Unity 2022.2 + HDRP 14.0.3). URP and mobile are not mentioned in the repository README. — [GitHub: Unity-Technologies/com.unity.demoteam.digital-human](https://github.com/Unity-Technologies/com.unity.demoteam.digital-human)
- Conflict: Unity's 2022 Enemies blog/coverage is summarised in search results as saying the package supports HDRP, URP and Built-in; the repository README lists only HDRP. Treat URP support as unconfirmed. Licence reported as Unity Companion License (commercial use permitted, tied to Unity). — [Unity Enemies blog](https://unity.com/blog/news/introducing-enemies-the-latest-evolution-in-high-fidelity-digital-humans-from-unity); [80.lv coverage](https://80.lv/articles/unity-s-digital-human-package-gets-several-improvements)
- The Heretic digital-human character asset is licensed for educational/non-commercial use only with attribution. — [Asset Store: The Heretic Digital Human](https://assetstore.unity.com/packages/templates/the-heretic-digital-human-hdrp-168620)

**Filament**
- Shading models: lit, subsurface, cloth, unlit, specularGlossiness (legacy). The subsurface model adds `thickness`, `subsurfaceColor`, `subsurfacePower`. The official guide currently shows these three headings without body text. — [Filament Materials guide](https://google.github.io/filament/main/materials.html)
- A third-party mirror of the docs gives `thickness` range [0..n], default 0.5; `subsurfacePower` default 12.234 (higher = tighter scattering); `subsurfaceColor` [0..1]; it lists skin, wax, marble, jade as intended uses. The mirror is internally inconsistent on the default of `subsurfaceColor`. — [Mintlify mirror: material properties](https://www.mintlify.com/google/filament/materials/material-properties); [Mintlify mirror: shading models](https://www.mintlify.com/google/filament/materials/shading-models)
- Cloth model's `subsurfaceColor` is explicitly not physically based, makes the model more expensive, and high values can interfere with shadows. — [Filament Materials guide](https://google.github.io/filament/Materials.md.html)
- Other lit-model properties relevant to skin/eyes: `clearCoat` (treat as 0 or 1; do not set it at all if unused because it adds a second layer), `clearCoatRoughness`, `clearCoatNormal`, `bentNormal`, `ambientOcclusion` (mainly affects IBL), `sheenColor`, refraction (`transmission`, `ior`, `absorption`, `thickness`, with `refractionMode` cubemap or screenspace), `postLightingColor` (non-physical, for special effects), `emissive` (nits + exposure weight). — [Filament Materials guide](https://google.github.io/filament/main/materials.html)

**Unreal mobile / MetaHuman**
- Unreal's shading-model docs describe Preintegrated Skin as a lower-cost alternative to Subsurface, and the rendering-feature table lists Subsurface and Preintegrated Skin as supported on Mobile Forward and Mobile Deferred. Subsurface Profile is the screen-space high-end model and (on desktop) requires TAA and a scene colour format with full alpha. — [Shading Models in Unreal Engine](https://dev.epicgames.com/documentation/unreal-engine/shading-models-in-unreal-engine); [Rendering features reference](https://dev.epicgames.com/documentation/unreal-engine/rendering-features-reference); [Subsurface Profile docs](https://dev.epicgames.com/documentation/unreal-engine/subsurface-profile-shading-model-in-unreal-engine)
- User reports (unconfirmed by Epic) that in UE 5.8 Subsurface Profile produces no SSS on mobile multi-pass deferred. — [Epic forum thread](https://forums.unrealengine.com/t/ue5-8-subsurface-profile-shading-model-produces-no-sss-effect-on-mobile-multi-pass-deferred-shading-works-correctly-on-desktop/2729810)
- Epic's MetaHuman configuration page: mobile skinning limit of 75 bones (`Compat.MAX_GPUSKIN_BONES=75`); 8K textures are not suitable for all platforms (lower `MaxLODSize`); `r.SSS.Burley.Quality=0` switches Burley SSS to a cheaper separable path; `r.SSS.HalfRes=1` runs SSS at half resolution; hair strand LODs 0–1 are not suitable for mobile, `r.HairStrands.UseCardsInsteadOfStrands=1` forces cards; `r.EarlyZPass=3` + `r.Mobile.EarlyZPassOnlyMaterialMasking=1` recommended for masked hair on Android/iOS. No per-device performance figures. — [MetaHuman requirements and configuration settings](https://dev.epicgames.com/documentation/metahuman/requirements-and-configuration-settings-for-metahumans-in-unreal-engine)

**RealityKit**
- `PhysicallyBasedMaterial` (struct available iOS 15+, macOS 12+) currently lists a "Configuring subsurface scattering" group: `subsurfaceColor`, `subsurfaceWeight`, `subsurfaceRadius`, `subsurfaceRadiusScale`, `subsurfaceScatterAnisotropy`, plus `bentNormal` and `enableSpecularOcclusion`, alongside `clearcoat`, `clearcoatRoughness`, `clearcoatNormal`, `sheen`, `specular`, `anisotropyLevel/Angle`, `ambientOcclusion`. The subsurface entries have no descriptive text on the page. — [Apple: PhysicallyBasedMaterial](https://developer.apple.com/documentation/realitykit/physicallybasedmaterial)

**glTF (asset interchange)**
- In the Khronos glTF extensions README, `KHR_materials_subsurface` is still listed as an initial draft (PR #1928); `KHR_materials_diffuse_transmission` is a release candidate; volume, transmission, sheen, clearcoat, specular, ior, anisotropy, dispersion are ratified. — [KhronosGroup/glTF extensions README](https://github.com/KhronosGroup/glTF/blob/main/extensions/README.md)

### Inferences
- Recommended mobile skin shader for this avatar: forward lit pass with (a) pre-integrated diffuse LUT indexed by N.L and a curvature value (a constant or a baked low-res curvature map is enough at 30k vertices), (b) GGX specular with F0 ~0.028 and roughness from a painted/generic roughness map, optionally a second broader lobe blended in, (c) baked AO with a slight red-tinted multi-bounce look, (d) thickness-map transmission on ears/nostrils. All of this is one pass, 1–2 extra texture fetches; it should fit 30+ fps on Adreno 6xx / Mali-G7x class (inference from the technique's structure, not measured).
- In Filament the built-in `subsurface` shading model is the zero-code route; a custom LUT-based diffuse cannot replace Filament's internal diffuse term from a material file without modifying the engine shaders, so the practical Filament options are: built-in subsurface model + thickness map, or lit model with a baked "scatter tint" folded into base colour/AO, or (non-physical) `postLightingColor`/emissive tricks for a red terminator. This is an inference from the materials guide's property list.
- In URP a pre-integrated skin model must be written as a custom HLSL/Shader Graph custom-lighting shader (no open-source, clearly licensed URP pre-integrated skin shader was found; the paid assets above exist). The LUT itself can be generated offline from Penner's published integral.
- Separable SSS (bentoBAUX) is suitable for the macOS prototype and a "high" tier only; three colour targets plus two 65-tap blurs is a poor fit for tile-based GPUs.
- RealityKit's new subsurface properties make a RealityKit path plausible on Apple platforms without CustomMaterial, but their OS availability and cost are undocumented in what was fetched.

### Gaps
- Could not read the body text of Filament's subsurface section or the Filament design doc's description of how the subsurface BRDF is implemented; values above come from a mirror. Verify defaults in `Materials.md.html` section 3.2 / Filament source.
- OS versions in which RealityKit's subsurface properties were introduced: not shown on the fetched page.
- Jimenez's separable SSS paper (CGF 2015) and its reported GPU timings were not retrieved; no citable cost figure.
- Unverified background: URP has no built-in subsurface/skin lighting model; HDRP's diffusion profile uses Burley normalized diffusion; Unreal's Subsurface Profile defaults to Burley with a separable fallback. Consistent with the cvar names above but not confirmed from a primary source in this session.
- Unverified background: dual-lobe specular for skin is standard in UE/HDRP digital-human shaders (two lobes, roughly 85/15 mix). Not sourced here.
- No evidence was found of Unity's Heretic/Enemies skin pipeline or MetaHuman full-quality skin running on phones; Epic's guidance is to drop to cheaper SSS paths, cards and lower LODs.

---

## Eyes

### Takeaway
Convincing real-time eyes come from a two-layer model (wet, sharp-specular cornea layer over a refracted iris/sclera layer), a darkened limbus, lid occlusion over the eyeball and a tear-line blend; HDRP ships all of this but its cornea-refraction node is HDRP-only, and no well-documented open-source URP or Filament eye shader was found. A cheap mobile version is parallax-offset iris + limbal ring + clear-coat specular + baked lid AO.

### Cited Findings
- HDRP eye model: two layers (cornea + surface fluid on top; sclera and iris seen through it); supports cornea refraction, caustics, pupil dilation, limbal darkening and subsurface scattering; the limbus is the darker border between cornea and sclera. — [Unity HDRP: Understand eyes (v17)](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/understand-eyes.html)
- Unity's Shader Graph Cornea Refraction node is listed as supported in HDRP and not in URP; default cornea IOR 1.333. — [Shader Graph: Cornea Refraction Node](https://docs.unity3d.com/Packages/com.unity.shadergraph@14.0/manual/Cornea-Refraction-Node.html)
- Jimenez et al. showed eye wetness, refraction and ambient occlusion can be approximated in a standard rasterisation pipeline (as summarised by Wood et al. 2015). — [Wood et al., arXiv 1505.05916](https://arxiv.org/pdf/1505.05916)
- Activision's GDC 2013 material stresses occlusion for eyes under HDR probes (eyes otherwise glow in the socket). — [Scribd mirror of "Next-Gen Character Rendering"](https://www.scribd.com/document/438787655/Next-Gen-Character-Rendering)
- Unity Digital Human package includes a tearline pass that blurs the normal buffer across materials, an eyelid blur pass and marker-driven eye occlusion (HDRP). — [GitHub: digital-human](https://github.com/Unity-Technologies/com.unity.demoteam.digital-human)
- Open source: `zulubo/EyeShader`, described as a PBR multipass eyeball shader for Unity, MIT licence; README states neither features nor pipeline (only 2 commits). A Unity forum thread shares source of a physically based refraction eye shader after Jimenez; licence not stated. — [GitHub: zulubo/EyeShader](https://github.com/zulubo/EyeShader); [Unity Discussions thread](https://discussions.unity.com/t/eye-shader-physically-based-refraction-source-code/646027)
- Filament offers the building blocks: clear-coat layer with its own normal (`clearCoatNormal`) and roughness, and refraction via cubemap or screen-space modes. — [Filament Materials guide](https://google.github.io/filament/main/materials.html)
- About two thirds of the eye's optical power is in the cornea (context for why refraction/parallax of the iris is visible). — [US patent 9336622 text](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/9336622)

### Inferences
- Cheap mobile eye recipe (single eyeball mesh, no separate cornea): (1) iris parallax/"physically based refraction" offset computed in the fragment shader from view vector and a cornea height mask — a few ALU instructions, no screen-space pass; (2) limbal ring as a radial darkening in the iris mask; (3) clear coat = 1 with low roughness and a smooth clear-coat normal for the wet highlight, while the base layer keeps the iris/sclera normal (Filament: `clearCoat` + `clearCoatNormal`; URP: second specular lobe in a custom shader); (4) lid shadow as a baked AO/gradient texture or a thin transparent "eye occlusion" shell multiplied over the eyeball; (5) optional tear-line strip mesh with high-gloss alpha blend. Cost is low; the blended occlusion shell and tear line add small overdraw only.
- With the current single-mesh avatar (eyes probably part of the photo texture), the highest-value step is separating eyeballs into their own geometry/material so the highlight moves with the light and gaze; a painted-in catchlight from the source photo contradicts the scene lighting.
- Ensure each preset has a light or bright HDRI region placed to produce a catchlight at roughly 10 or 2 o'clock in the iris; this is cinematography practice (see backgrounds section gap) and costs nothing.
- Caustics on the iris can be faked with a light-direction-dependent brightening on the side of the iris opposite the light (inference; HDRP lists caustics as a feature but the method was not retrieved).

### Gaps
- The original Jimenez eye-rendering slides (GDC 2013 / SIGGRAPH 2016 "Practical real-time strategies for accurate indirect occlusion", eye shader details) were not retrieved; specifics (refraction formula, reflection occlusion) are not cited.
- No open-source Filament eye material found. No open-source URP eye shader with stated features and licence found beyond the sparse MIT repo above.
- No data on cost of screen-space refraction for cornea on mobile.

---

## Teeth and mouth interior

### Takeaway
Published real-time practice is mostly non-physical: occlusion/darkening driven by mouth opening, a boundary colour between teeth and gums, and light subsurface tint; physically layered tooth models are only needed for extreme close-ups.

### Cited Findings
- Unity's Digital Human package uses custom marker-driven occlusion for teeth (and eyes) and ships a teeth shader graph (HDRP). — [GitHub: digital-human](https://github.com/Unity-Technologies/com.unity.demoteam.digital-human)
- Epic's digital-human notes: a boundary bleed colour is used where teeth meet skin/gums, and screen-space scattering can cause halo artefacts where lips and teeth are close; improved contact shadowing for subsurface profiles is listed. — [Unreal Digital Humans showcase docs (UE 4.26, dated)](https://docs.unrealengine.com/4.26/Resources/Showcases/DigitalHumans)
- Reischl, Derzapf, Guthe (Computer Graphics Forum, 2020): physically based real-time teeth using Henyey-Greenstein scattering on proxy geometry with a dentin core. — [Eurographics DL](https://diglib.eg.org/handle/10.1111/cgf13665)
- A 2013 Clemson MFA thesis concluded non-physical shading is convincing for most shots; a layered physically based model matters only in extreme close-ups of the mouth. — [Clemson thesis](https://open.clemson.edu/all_theses/1766)
- Reallusion's Digital Human Shader (commercial tool, for reference only) exposes teeth/gum SSS and moisture controls. — [Reallusion](https://www.reallusion.com/character-creator/digital-human-shader.html)

### Inferences
- Mobile recipe: multiply mouth-interior and teeth albedo by a scalar driven by the jawOpen blendshape weight (darker when nearly closed, never fully lit), plus a baked vertical AO gradient so back teeth and throat fall to near black; reduce IBL specular inside the mouth (specular occlusion) so the cavity does not reflect the sky; keep teeth slightly off-white with a warm tint and moderate roughness. Zero extra passes.
- Since the avatar is a single mesh today, mouth interior needs its own geometry (mouth bag, teeth, tongue) and material; a generic asset is acceptable because teeth are seen briefly and in shadow.

### Gaps
- No primary source found describing the exact "darken by jaw opening" formula used in a shipped title; the recipe above is common practice reported second-hand and by inference.
- Unverified background: MetaHuman teeth material uses a mouth-occlusion parameter tied to jaw opening.

---

## Hair cards on mobile (not present yet; guidance for when added)

### Takeaway
Cards with a Kajiya-Kay-style specular are the mobile-appropriate route (Epic and Unity both steer mobile away from strands); the hard part is transparency: alpha test + alpha-to-coverage under MSAA or dither/hashed alpha avoids sorting and blending overdraw, but A2C behaviour varies across mobile GPUs and dither is noisy without temporal filtering.

### Cited Findings
- HDRP hair: "Approximate" material type is based on Kajiya-Kay, is cheaper, and ignores roughness-dependent spread; "Physical" is Marschner-based; cards recommended for secondary characters/LODs, strands only for main characters. — [Unity HDRP hair shader docs](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@15.0/manual/hair-shader.html)
- Epic: strand groom LODs 0–1 are not suitable for mobile; force cards; early-Z pass with masked-material-only setting speeds up hair on Android/iOS. — [MetaHuman requirements](https://dev.epicgames.com/documentation/metahuman/requirements-and-configuration-settings-for-metahumans-in-unreal-engine)
- Filament: `masked` blending enables alpha-to-coverage automatically; `alphaToCoverage` is only meaningful with MSAA; `transparencyMode` `twoPassesOneSide` (depth first, then colour) and `twoPassesTwoSides` (back faces then front faces) exist for blended geometry. — [Filament Materials guide](https://google.github.io/filament/main/materials.html)
- Alpha-to-coverage could not be reliably predicted across mobile GPUs in a Unity forum test; platform differences also reported in WebGL. — [Unity forum thread](https://forum.unity.com/threads/alpha-to-coverage-doesnt-work-reliably-on-mobile-devices.686842/)
- Dithered/hashed alpha removes depth sorting and blending overdraw, at the price of visible noise; hashed alpha testing (Wyman & McGuire 2017) stabilises it. — [Wyman & McGuire, Hashed Alpha Testing](https://research.nvidia.com/sites/default/files/pubs/2017-02_Hashed-Alpha-Testing/Wyman2017Hashed.pdf); [three.js forum: alpha test vs alpha hash](https://discourse.threejs.org/t/alpha-test-vs-alpha-hash/44493)
- Alpha-to-coverage suits heavily intersecting card hair where sorted blending fails. — [Smush Material Research: transparency](https://scanmountgoat.github.io/Smush-Material-Research/materials/transparency)

### Inferences
- Order of preference on mobile: (1) opaque "hair cap"/shell mesh under the cards so cards never reveal scalp; (2) depth-prepass with alpha test, then colour pass with depth-equal (maps to Filament `twoPassesOneSide` idea and Epic's early-Z recommendation); (3) A2C with 4x MSAA where it behaves; (4) a thin blended outer layer only for fly-aways, sorted back-to-front by card root. Avoid full alpha-blended hair: overdraw is the main mobile cost.
- For a short-term "no hair" state, a low-poly opaque hair cap or stylised hair mesh with anisotropic (Kajiya-Kay) highlight is far cheaper and less uncanny than a bald photo-textured scalp.

### Gaps
- No measured overdraw/frame-time data for hair cards on named mobile GPUs found.
- No open-source URP hair-card shader with clear licence identified in this session. Filament has no dedicated hair model in the materials guide (anisotropy on the lit model would be the stand-in) — the anisotropy property was not re-verified in the fetched excerpt.

---

## Lighting: IBL, key/fill/rim, matching a photographic backdrop, light estimation, shadows, AO

### Takeaway
Use a prefiltered HDRI (CC0 from Poly Haven) per preset for ambient/specular, plus one shadow-casting soft key and optional rim; AO should be baked (texture and/or bent normals) because SSAO is discouraged on tile-based GPUs. For live-camera backgrounds, ARCore Environmental HDR and ARKit both deliver a main directional light plus second-order spherical harmonics (27 floats), and ARKit face tracking estimates directional light from the user's own face.

### Cited Findings
- Poly Haven assets (HDRIs, textures, models) are CC0: any purpose including commercial, no attribution required, redistribution allowed (site logos/renders/text are not CC0; scraping the site is prohibited by ToS). — [Poly Haven licence](https://polyhaven.com/license)
- ARCore Environmental HDR mode outputs a main directional light, ambient spherical harmonics (27 coefficients) and an HDR cubemap (six RGBA FP16 faces); the cubemap targets medium-to-high gloss reflections. — [ARCore lighting estimation](https://developers.google.com/ar/develop/lighting-estimation); [ARCore C API light estimate](https://developers.google.com/ar/reference/c/group/ar-light-estimate)
- ARKit: in a face-tracking session with light estimation, the detected face is used as a light probe; `ARDirectionalLightEstimate` provides `primaryLightDirection`, `primaryLightIntensity` and second-order SH coefficients (3 x 9 = 27 floats). In world tracking, `AREnvironmentProbeAnchor` with automatic environment texturing provides cube-map environment textures. — [Apple: ARDirectionalLightEstimate](https://developer.apple.com/documentation/arkit/ardirectionallightestimate); [Apple: AREnvironmentProbeAnchor](https://developer.apple.com/documentation/arkit/arenvironmentprobeanchor)
- Filament: `ambientOcclusion` mainly affects IBL; `bentNormal` improves indirect lighting; specular AO option is `none` by default on mobile, with `simple` and `bentNormals` available; multi-bounce AO off by default on mobile. — [Filament Materials guide](https://google.github.io/filament/Materials.md.html)
- RealityKit `PhysicallyBasedMaterial` now has `bentNormal` and `enableSpecularOcclusion`. — [Apple: PhysicallyBasedMaterial](https://developer.apple.com/documentation/realitykit/physicallybasedmaterial)
- URP SSAO: has a Downsample option (half-res AO pass) and an "After Opaque" mode that Unity says can improve performance on tile-based mobile GPUs but may over-darken areas that already have baked occlusion; Unity's XR/mobile optimisation page recommends disabling SSAO on such devices. Unity pages disagree on rating its cost Medium vs High. — [URP SSAO renderer feature reference](https://docs.unity3d.com/Manual/urp/ssao-renderer-feature-reference.html); [URP untethered-device optimisation](https://docs.unity3d.com/Manual/urp/xr-untethered-device-optimization.html)
- Jimenez/von der Pahlen describe a per-character colour-bleed AO formula (AO tinted rather than grey for skin). — [Scribd mirror of "Next-Gen Character Rendering"](https://www.scribd.com/document/438787655/Next-Gen-Character-Rendering)
- Penner's deck includes cheap soft-shadow tricks for characters (masked variance shadow maps; PCF using pixel-quad messages) and treats shadow-edge scattering as part of the skin look. — [Penner deck](https://www.slideshare.net/slideshow/penner-preintegrated-skin-rendering-siggraph-2011-advances-in-realtime-rendering-course/13966747)

### Inferences
- Preset lighting = one prefiltered cubemap (256 px per face is typically enough for skin-roughness reflections) + SH for diffuse + one directional/spot key with a small, tightly fitted shadow map covering only the head and shoulders (e.g. 512–1024 px, PCF) + optional unshadowed rim. One shadow map over one 30k-vertex mesh is cheap on any target.
- Match IBL to a 2D photographic backdrop by: choosing an HDRI of the same kind of place, rotating it so its brightest region agrees with the plate's light direction, scaling/tinting its intensity to the plate's average colour, and placing the key on the same side. If the backdrop is itself an HDRI (skybox), light with that same HDRI — consistency is then automatic.
- Because the albedo has lighting baked in, prefer a key direction that agrees with the baked shading (photos usually front/top lit) and keep key:fill ratio low (soft, e.g. 2:1) so dynamic shading adds form without fighting the texture.
- Baked AO (from the mesh, computed once at avatar-generation time, stored per-vertex or in the 2K texture's spare channel) with slight warm tint gives most of the benefit of SSAO at zero runtime cost; add bent normals only if the generation pipeline can bake them.
- Live camera background: feed ARKit/ARCore SH + main light into the engine each frame; on the front camera (face tracking) ARKit's face-as-light-probe estimate is directly applicable to lighting an avatar that replaces the user's face.

### Gaps
- Filament IBL specifics (SH band count, `cmgen` prefiltering, cost of clear-coat IBL) were not re-verified this session. Unverified background: Filament uses 3-band SH for diffuse irradiance and a prefiltered mip chain + DFG LUT for specular; URP uses reflection probes + SH ambient probe.
- Lighting estimation from a single user photo (as opposed to live camera): no engine-level API; research methods exist (see de-lighting section) but nothing mobile-ready was verified.
- Contact shadows: Filament and HDRP have screen-space contact shadows (unverified background); URP has none built in. No mobile cost data found.
- Other CC0 HDRI sources (e.g. ambientCG) were not verified this session.

---

## Texture with baked-in lighting: de-lighting vs adapting the scene lighting

### Takeaway
Research in 2025–2026 offers face de-lighting priors (including an open-source one, OpenDelight), but nothing verified as a drop-in for a few casual phone photos; with only a partially de-lit albedo, the robust production approach is to make scene lighting agree with the baked lighting and reduce the contrast of dynamic lighting rather than fully relight.

### Cited Findings
- OpenDelight (arXiv 2605.05636, 2026): an open-source de-lighting prior for in-the-wild facial appearance capture with a released 4K relightable scan dataset built from NeRSemble; the authors note that the proprietary SwitchLight still leaves baked-shading artefacts under complex lighting. — [alphaXiv entry](https://www.alphaxiv.org/abs/2605.05636.md)
- URAvatar (arXiv 2410.24223, Oct 2024): relightable Gaussian codec avatar from a single phone scan, by fine-tuning a pretrained relightable prior; estimates albedo in screen space and unwraps to UV. Code release not confirmed. — [arXiv](https://arxiv.org/abs/2410.24223)
- "Using Gaussian Splats to Create High-Fidelity Facial Geometry and Texture" (arXiv 2512.16397, Dec 2025): obtains a de-lit albedo via a relightable Gaussian model, regularised by a PCA model of MetaHuman facial textures, without a light stage. — [arXiv](https://arxiv.org/html/2512.16397v1)
- LightHeadEd (arXiv 2504.09671, Apr 2025) and "High-Res Facial Appearance Capture from Polarized Smartphone Images" (arXiv 2212.01160): albedo/normal/specular separation using polarised smartphone capture — requires polarisers, i.e. controlled capture. — [LightHeadEd](https://arxiv.org/abs/2504.09671); [Polarized smartphone capture](https://arxiv.org/pdf/2212.01160)
- Deep Inverse Shading (AAAI): a de-shading module that removes baked shading from albedo using generative priors. — [AAAI proceedings PDF](https://ojs.aaai.org/index.php/AAAI/article/download/38039/42001)
- Filament offers `unlit` shading and non-physical `postLightingColor`/`emissive` that can be used to mix unlit texture colour with lit shading. — [Filament Materials guide](https://google.github.io/filament/main/materials.html)

### Inferences
- With a partially de-lit albedo, what tends to look best (ordered): (1) remove only low-frequency shading from the texture (e.g. divide by a heavily blurred luminance or by an SH-lit render of the fitted mesh, clamp the correction) — keeps pores/colour, removes the gross gradient; (2) light with high ambient-to-key ratio (IBL-dominant, soft key ~1 stop over fill) from the same side as the residual baked key; (3) blend lit and unlit: final = lerp(unlit albedo, lit result, k) with k ~0.5–0.8, or equivalently route a fraction of base colour to emissive — preserves the photographic look while still responding to preset changes; (4) keep specular fully dynamic (specular is what signals "this is lit by this scene") while damping dynamic diffuse; (5) grade avatar and backdrop together so residual mismatches read as "camera look".
- Baked specular highlights (forehead/nose shine) are more damaging than baked diffuse shading because they do not move; clamp or inpaint highlights in the texture at generation time.
- Presets with strongly directional light (outdoor sun) will expose baked lighting most; implement "outdoor" as open shade/overcast or golden-hour with large soft key rather than hard noon sun.

### Gaps
- No production talk or documentation was found that describes how shipping photo-to-avatar products handle baked lighting; the ordered list above is inference.
- Code availability and licences of URAvatar, LightHeadEd, DIS were not checked; OpenDelight's licence was not read (the report writer should not state a licence for it).
- Unverified background: Unity published a "De-Lighting Tool" (2017) for photogrammetry textures that uses AO/bent-normal/position bakes; not verified this session.

---

## Post-processing and camera realism

### Takeaway
Tone mapping and grading are nearly free (a LUT in the final blit) and matter most; Khronos PBR Neutral and AgX are both available in Filament, while Unity has no confirmed native PBR Neutral (community AgX LUTs exist). On tile-based mobile GPUs MSAA is the anti-aliasing of choice; TAA is feasible but bandwidth-heavy; SSAO and any effect that forces extra full-screen passes are the costly ones.

### Cited Findings
- Khronos PBR Neutral (released 2024) aims for 1:1 base-colour matching under neutral light and is positioned as complementary to filmic mappers; Khronos' own guidance is that filmic curves (ACES, AgX) suit strongly HDR scenes. Adopters named at launch include Filament, three.js, Babylon.js, Blender, model-viewer. Launch coverage notes sRGB output only. — [Khronos release via GameDev.net](https://gamedev.net/news/khronos-pbr-neutral-tone-mapper-released-for-true-to-life-color-rendering-of-3d-objects-r2733)
- Filament tone mappers: ACESLegacy (the default; applies ~1.6x brightness), Filmic (legacy, not recommended), PBRNeutral, AgX (with GOLDEN and PUNCHY looks), and a parametric GenericToneMapper (contrast, midGrayIn/Out, hdrMax); all are baked into the ColorGrading 3D LUT. Source is a docs mirror. — [Mintlify mirror: Filament tone mapper API](https://www.mintlify.com/google/filament/api/tone-mapper)
- Unity: a user thread states Unity still ships ACES 1.0 only for filmic/HDR output (user claim, not official); community AgX LUTs compatible with BIRP/URP/HDRP exist. — [Unity Discussions](https://discussions.unity.com/t/unity-needs-better-tonemappers-especially-for-hdr/1693305); [GitHub: unitycoder/AgX-Tonemapping-Unity](https://github.com/unitycoder/AgX-Tonemapping-Unity)
- AgX base look is deliberately less saturated than ACES Filmic; scenes lit for one look different under the other. — [three.js forum: Tone Mapping Overview](https://discourse.threejs.org/t/tone-mapping-overview/75204)
- MSAA on tile-based GPUs can be close to free if multisample data stays in tile memory and only the resolved result is stored; a wrong store op can cost more than 5x; 4x MSAA recommended in that article. — [Medium: "Multisampled Anti-aliasing For Almost Free"](https://medium.com/p/21794c479cb9)
- Unity URP docs: 2x MSAA is a good balance on tile-based devices; MSAA breaks on-tile post-processing/tile-only mode; post-processing without on-tile support adds intermediate textures and a final blit; disabling HDR, depth texture and opaque texture is suggested for constrained devices; if Opaque Texture is enabled on platforms lacking StoreAndResolve, MSAA is ignored. — [URP untethered-device optimisation](https://docs.unity3d.com/Manual/urp/xr-untethered-device-optimization.html); [URP Asset reference](https://docs.unity3d.com/Manual/urp/universalrp-asset.html)
- Arm (2017 blog): TAA is relatively cheap even on mobile and useful when MSAA is not possible, but its resolve is bandwidth-heavy compared with other post effects. — [Arm blog: Temporal Anti-Aliasing](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/temporal-anti-aliasing)
- Samsung (2021): MSAA resolved in a single render pass remains the recommended AA; otherwise CMAA is preferred over FXAA. — [Samsung Developers: CMAA](https://developer.samsung.com/galaxy-gamedev/blog/en/2021/06/01/using-conservative-morphological-anti-aliasing-to-improve-game-visuals)
- Filament: `specularAntiAliasing` material option (off by default) reduces specular shimmer. — [Filament Materials guide](https://google.github.io/filament/Materials.md.html)

### Inferences
- For photo-derived skin, PBR Neutral or AgX keeps skin hue/saturation closer to the source photo than ACES, which adds contrast and hue shifts in bright warm tones; ACES-style curves suit the strongly lit "outdoor" preset if a filmic look is wanted. Whatever is chosen, the backdrop must pass through the same tone map/grade (render the plate in linear before the tone map, or pre-grade it to match).
- Mobile post stack for a talking head, in one combined final pass: exposure -> tone-map+grade LUT -> vignette -> film grain -> (optional) sharpen. Add bloom only with a small downsample chain on high tier. This is one full-screen pass over the base cost.
- Depth of field: with a 2D backdrop, pre-blur the plate (offline or once at preset load) — zero runtime cost and no edge artefacts. Runtime DoF is only warranted for 3D-room presets on high tier; the avatar itself (head and shoulders at 1–1.5 m, 50–85 mm equivalent) stays essentially in focus.
- AA choice: 4x MSAA in forward (helps silhouette, and later hair A2C) + specular AA in the material; skip TAA on mobile because a talking head has constant small facial motion that ghosts, and TAA adds history buffers.
- Colour-match avatar to plate: match black level and white point first (lift avatar blacks to the plate's haze level), then saturation, then add shared grain; a tiny shared chromatic/blur softness (avatar rendered at slightly lower sharpness than a crisp CG edge) reduces cut-out look.

### Gaps
- The URP anti-aliasing manual page redirected and was not read; URP's current list (FXAA, SMAA, TAA, MSAA, STP) and its mobile advice are unverified background.
- No source comparing tone mappers specifically on skin tones.
- Filament `View` option structs (bloom, DoF, SSAO, TAA, MSAA, dynamic resolution, vignette) exist per background knowledge but were not verified; no cost data.
- RealityKit post-processing hooks (render callbacks on iOS/macOS) and their status in 2026 not verified.

---

## Backgrounds and integrating the subject; portrait cinematography

### Takeaway
A pre-blurred 2D plate lit-matched by an HDRI is the cheapest convincing background; a real HDRI skybox gives automatic lighting consistency; a 3D room is costlier and only pays off if parallax is needed. Camera distance matters perceptually: faces photographed from within personal space are judged less trustworthy and attractive, supporting a longer virtual lens at a larger distance.

### Cited Findings
- Bryan, Perona, Adolphs (PLOS ONE 2012): faces photographed from within personal space received lower ratings of trustworthiness, competence and attractiveness and lower investments in a trust game than the same faces photographed from farther away (about seven feet for the far condition per press material; close distance reported as roughly two feet by one outlet), controlling for image size, expression and lighting; observers did not consciously notice the perspective warping. — [PLOS ONE via PMC](https://pmc.ncbi.nlm.nih.gov/articles/PMC3448657)
- ARKit environment probes / ARCore HDR cubemaps provide environment textures when the background is the live camera. — [Apple: AREnvironmentProbeAnchor](https://developer.apple.com/documentation/arkit/arenvironmentprobeanchor); [ARCore lighting estimation](https://developers.google.com/ar/develop/lighting-estimation)
- Poly Haven HDRIs (CC0) can serve both as skybox background and as light source. — [Poly Haven licence](https://polyhaven.com/license)

### Inferences
- Virtual camera: place it ~1.2–2 m from the head and use a vertical FOV giving a 50–85 mm full-frame-equivalent framing (roughly 16–27 degrees vertical FOV for a landscape 36x24 frame; compute for the app's aspect). Avoid phone-selfie perspective (short distance, wide FOV), which both distorts the approximate geometry and, per the PLOS ONE study, lowers social ratings.
- Background options, cost and integration:
  - 2D plate, pre-blurred: one textured quad or the clear pass; choose plates shot at similar focal length and eye height; add a matching HDRI for lighting. Lowest cost.
  - HDRI skybox as background: sample a blurred mip of the same cubemap used for lighting; free consistency; perspective always matches camera rotation; resolution limits sharpness (acceptable because the background should be defocused anyway).
  - 3D room: needs its own lightmaps/probes and draw calls; allows parallax with camera moves and real DoF; highest cost.
  - Live camera feed: lighting from ARKit/ARCore estimation; needs noise/grain and exposure matching to the camera image.
- Integration aids: (a) "light wrap" — add a fraction of blurred background colour onto the avatar's silhouette edge (can be done in the avatar shader using a Fresnel term and the low-mip skybox colour, no extra pass); (b) rim light coloured from the background's bright side; (c) for head-and-shoulders framing no ground contact is needed, but if a desk/chair is visible use a shadow-catcher plane or a baked soft blob; (d) shared grain and vignette over the composite.
- Preset structure (at least three: indoor/home, office, outdoor), as a data record: `{ HDRI cubemap + SH, HDRI rotation and intensity, key light (direction, colour temperature, intensity, shadow softness), fill/rim lights, backdrop (plate image or skybox mip level or 3D scene id), backdrop blur amount, camera (FOV, distance, height), exposure, tone mapper + grade LUT, grain/vignette amounts, lit/unlit blend factor k }`. Switching presets = swapping textures and uniforms, no shader variants. Suggested starting ratios: indoor warm key ~3200–4000 K with soft window fill; office neutral ~4500–5500 K overhead-soft with low contrast; outdoor open-shade/golden-hour ~5600–6500 K with a stronger rim.

### Gaps
- No citable source retrieved for classic portrait-lighting guidance (key at ~30–45 degrees to the side and above, Rembrandt/loop patterns, catchlight placement) or for compositing "light wrap"; these are standard practice but unsourced here.
- No source found comparing viewer preference between 2D plate, HDRI and 3D backgrounds for avatars.

---

## Performance budgets, thermals, texture sizes and compression

### Takeaway
No public per-effect millisecond numbers were found for the target devices; the actionable guidance is structural (forward rendering, MSAA resolved on-tile, minimal full-screen passes, no SSAO) plus thermal management via Android's ADPF, where case studies show unthrottled games dropping from 60 to ~32 fps within about four minutes. ASTC 6x6 is the common mobile default, with 4x4/5x5 for normal maps when quality matters.

### Cited Findings
- Android ADPF Thermal API: headroom from 0.0 (no throttling) to 1.0 (severe throttling), with forecasting; supported on most devices from Android 11 (Thermal API) and Android 12 (Performance Hint API); Google advises reacting gradually before severe throttling and testing for 15+ minutes. — [Android Thermal API](https://developer.android.com/games/optimize/adpf/thermal); [ADPF best practices](https://developer.android.com/games/optimize/adpf/best-practices-adpf)
- NCSoft Lineage W on Pixel 6 without adaptive control: 60 fps fell to 32 fps and thermal headroom hit 1.0 at about 4 minutes. Netmarble reduced average thermal headroom from 1.04 to 0.92 using dynamic resolution and adaptive frame rate. — [Android case study: Lineage W](https://developer.android.com/stories/games/lineagew-adpf); [Android case study: Netmarble](https://developer.android.com/stories/games/netmarble-got-adpf)
- ASTC: 6x6 (3.56 bpp) is the block size most commonly used by mobile apps; astcenc improvements (normal-map heuristics targeted in astcenc 4.4, with thorough search) make 6x6 viable for normal maps; all ASTC blocks are 128 bits so larger blocks mean lower bitrate. — [Arm blog on ASTC compression](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/yet-more-astc-compression)
- NVIDIA's ASTC guide suggests 4x4 for high-quality normal maps, 5x5 for lower quality, and 6x6 or larger for single-channel masks (table text was garbled in retrieval; treat as approximate). Unity's guidance: no single best block size; 5x5 or 6x6 is a good starting point. — [NVIDIA: ASTC for game assets](https://developer.nvidia.com/astc-texture-compression-for-game-assets); [Unity Learn: texture settings](https://learn.unity.com/tutorial/editing-texture-settings-8595)
- Epic: MetaHuman's 8K textures are not suitable for all platforms; cap with `MaxLODSize` on mobile; 75-bone skinning limit on mobile. — [MetaHuman requirements](https://dev.epicgames.com/documentation/metahuman/requirements-and-configuration-settings-for-metahumans-in-unreal-engine)
- Arm's SIGGRAPH 2018 mobile rendering deck found MSAA very expensive with micro-geometry in its test scenes and benchmarked in LDR to avoid the constant overhead of HDR bloom. — [Arm SIGGRAPH 2018 deck (PDF)](https://community.arm.com:443/cfs-file/__key/communityserver-blogs-components-weblogfiles/00-00-00-20-66/5127.siggraph_2D00_2018_2D00_mmg_2D00_3_2D00_rendering_2D00_hanskristian.pdf)
- Arm community material states that MSAA combined with multipass/deferred shading at least quadruples the on-chip tile buffer requirement, which can force smaller tiles (exact Arm page not pinned down in retrieval; one candidate is the Mali-G77 MSAA forum thread). — [Arm community forum: MSAA on Mali-G77](https://community.arm.com/support-forums/f/graphics-gaming-and-vr-forum/56051/some-questions-about-msaa-on-mali-g77/183981)

### Inferences
- Budget framing: 30 fps = 33.3 ms; for sustained multi-minute sessions target ~50–60% GPU utilisation at 30 fps on the mid-range Android device (i.e. the frame should render in roughly 16–20 ms unthrottled) so thermal throttling does not push it below 30. The Lineage W data shows sustained performance can be about half of peak after ~4 minutes.
- This scene is light: one 30k-vertex skinned/blendshaped mesh, 1 shadow map, 1 forward pass, 1 post pass. The dominant GPU cost is fragment shading of the face at close-up (it can cover 30–50% of the screen) and resolution; use render scale (e.g. 0.8–0.85) or dynamic resolution driven by ADPF headroom as the first quality lever, then drop bloom, then shadow resolution. Blendshape evaluation (many targets x 30k vertices) may be the CPU/vertex bottleneck rather than shading.
- Textures: 2K albedo is the given; ASTC 4x4 or 5x5 for face albedo (skin gradients band easily), 5x5/6x6 for normal (encode as two-channel X+Y), pack AO/roughness/thickness/curvature into one 1K–2K ASTC 6x6 mask texture. Generic tiling 512 px micro-normal for pores adds detail the 2K photo texture lacks at close-up for one extra fetch. For avatars generated on device, ASTC encoding time matters: either ship uncompressed RGBA8 for the user texture (2K RGBA8 with mips ~21 MB) or encode with a fast astcenc preset in the background.
- iOS: cap at 30 fps via display link/preferred frame rate and watch `ProcessInfo.thermalState` (unverified background) for the same degradation ladder.

### Gaps
- No frame-time measurements for any listed effect on Adreno 6xx/7xx, Mali-G6x/G7x or recent iPhones were found; no guidance document gives a 30-fps-specific budget.
- Qualcomm Adreno developer guidance was not retrieved.
- Unverified background: Unity's Adaptive Performance package wraps ADPF/Samsung GameSDK; iOS thermal state API.

---

## Uncanny valley and perception

### Takeaway
Research indicates realism level alone predicts appeal poorly; mismatches (between shape and material realism, or between appearance and behaviour) and "in-between" render quality are what hurt, and eyes/face rendering is the area most prone to eeriness. For an approximately-shaped avatar this argues for coherent, slightly softened realism over maximal sharp detail.

### Cited Findings
- McDonnell, Breidt, Bulthoff (ACM TOG / SIGGRAPH 2012), "Render me Real?": render style changes appeal and perceived realism of animated virtual humans; highly realistic and highly abstract styles were both appealing, in-between styles were not. — [SIGGRAPH history archive entry](https://history.siggraph.org/?p=110570); [later TCD paper summarising it (ACM TAP 2019)](https://www.scss.tcd.ie/Rachel.McDonnell/papers/TAP2019.pdf)
- Zell et al. (ACM TOG 34(6), SIGGRAPH Asia 2015), "To Stylize or not to Stylize?": studied combinations of shape and material stylisation on static faces; informal slide summary: material/texture drives appeal, smooth skin and matching shape/material levels with neutral or positive expressions were preferred, while uneven pigmentation and shape/material mismatch scored worse. (Findings taken from presenter slides; the paper itself could not be opened.) — [Publication record](https://pub.uni-bielefeld.de/record/2772349); [SIGGRAPH Asia 2015 slides](https://cg.cs.tu-dortmund.de/downloads/publications/2015/sigasia2015-slides.pdf)
- Realism is reported as a poor predictor of appeal or eeriness; rendering of the eyes and face is particularly prone to making a character look eerie (attribution to a specific study unclear in the retrieved snippet). — [SciTePress 2016 paper](https://www.scitepress.org/Papers/2016/56839/56839.pdf)
- A mismatch between realism of behaviour and realism of appearance lowers co-presence; several studies report more favourable interactions with stylised than realistic characters (cited in a 2025 Virtual Reality journal paper). — [Springer, Virtual Reality 2025](https://link.springer.com/article/10.1007/s10055-025-01238-6)
- Camera distance/perspective affects trust and attractiveness judgements without viewers noticing. — [Bryan, Perona, Adolphs 2012](https://pmc.ncbi.nlm.nih.gov/articles/PMC3448657)

### Inferences
- With geometry only approximately like the person and a photo texture, the avatar already sits near "high realism in texture, medium realism in shape/motion" — a mismatch. Mitigations consistent with the findings: keep skin slightly smoothed and evenly lit (do not add harsh pore-level specular or strong SSS contrast), spend effort on eyes (separate geometry, live highlight, lid shadow, gaze/blink micro-motion), keep lighting consistent between avatar and background, and keep animation quality at the same level as visual quality (subtle head motion, blinks, saccades) — a very realistic still that moves stiffly is worse than a slightly softer render that moves well.
- Uneven pigmentation scoring worse suggests cleaning blotchy baked shading/shine from the photo texture benefits appeal as well as relightability.

### Gaps
- Full text of Zell 2015 (PDF over size limit) and McDonnell 2012 were not read; specific effect sizes and the precise claim about which of shape vs material dominates perceived realism are unverified. Unverified background: Zell et al. report shape as the main determinant of perceived realism and material as the main determinant of appeal.
- No 2023–2026 IEEE VR / ACM TAP study on photo-derived mobile avatars specifically was retrieved; MacDorman's mismatch studies were not retrieved.
- No quantitative ranking of cues (eyes vs skin vs micro-motion vs lighting consistency) from a single study was found.

---

## Reference implementations and talks; what has been shown on phones

### Takeaway
The canonical references (GPU Gems 3 ch. 14, Penner 2011, Jimenez/Activision 2013, Unity Digital Human, Epic MetaHuman docs, Filament materials guide) are desktop/console-first; the only explicit mobile guidance found is Epic's (cheaper SSS paths, cards, texture caps, 75 bones) and engine defaults in Filament/URP. No source showed the Heretic/Enemies pipeline on phones.

### Cited Findings
- GPU Gems 3 ch. 14 (d'Eon & Luebke, 2007) — texture-space diffusion, sum-of-Gaussians, skin specular; free to read online. — [NVIDIA](https://developer.nvidia.com/gpugems/gpugems3/part-iii-rendering/chapter-14-advanced-techniques-realistic-real-time-skin)
- Penner, "Pre-Integrated Skin Shading", SIGGRAPH 2011 Advances in Real-Time Rendering course; GPU Pro 2 chapter with sample code. — [SlideShare copy](https://www.slideshare.net/slideshow/penner-preintegrated-skin-rendering-siggraph-2011-advances-in-realtime-rendering-course/13966747)
- Jimenez & von der Pahlen, "Next-Generation Character Rendering" (GDC 2013): skin, eyes, occlusion. — [Scribd mirror](https://www.scribd.com/document/438787655/Next-Gen-Character-Rendering)
- Unity Digital Human package (Heretic 2020 / Enemies 2022 tech): HDRP; skin, eye, teeth, hair graphs; tearline; occlusion. — [GitHub](https://github.com/Unity-Technologies/com.unity.demoteam.digital-human); [Unity Enemies page](https://unity.com/demos/enemies)
- Unity HDRP eye and hair documentation as readable descriptions of the models. — [HDRP: Understand eyes](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/understand-eyes.html); [HDRP hair shader](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@15.0/manual/hair-shader.html)
- Epic MetaHuman mobile configuration; sample project includes iOS and Android scalability configs. — [MetaHuman requirements](https://dev.epicgames.com/documentation/metahuman/requirements-and-configuration-settings-for-metahumans-in-unreal-engine)
- Filament materials guide (shading models, AO/bent normals, clear coat, refraction, blending/A2C, mobile defaults). — [Filament Materials guide](https://google.github.io/filament/main/materials.html)
- Open-source code with licence notes: bentoBAUX separable SSS for Unity 6 URP (no formal code licence; "use with credit"); zulubo/EyeShader (MIT, sparse); JohannesDeml skin shader (licence not checked); unitycoder AgX LUTs for Unity (licence not checked); Poly Haven HDRIs (CC0). — [bentoBAUX](https://bentobaux.github.io/posts/separable-subsurface-scattering-in-unity-6/); [zulubo/EyeShader](https://github.com/zulubo/EyeShader); [JohannesDeml](https://github.com/JohannesDeml/Unity-Human-Skin-Shader-PC); [AgX LUTs](https://github.com/unitycoder/AgX-Tonemapping-Unity); [Poly Haven licence](https://polyhaven.com/license)

### Inferences
- For the macOS prototype, the fastest route to a credible look with zero third-party code is: Filament (lit or subsurface model + clear-coat eyes + PBR Neutral/AgX ColorGrading + CC0 HDRI) or RealityKit `PhysicallyBasedMaterial` (now with subsurface and bent-normal properties); both then carry to iOS, and Filament carries to Android unchanged. Unity URP needs a custom skin/eye shader (or a paid asset) to reach the same point.
- Licence summary for recommendations: Filament itself is Apache-2.0 (unverified background); Unity Digital Human package is Unity Companion License (usable only within Unity, HDRP); Heretic character asset is non-commercial; Poly Haven is CC0; the Asset Store shaders are paid commercial assets under the Asset Store EULA (not avatar SDKs, but not open source).

### Gaps
- SIGGRAPH "Physically Based Shading in Theory and Practice" notes on skin/hair, Jimenez's SIGGRAPH 2015/2016 material, and GPU Pro chapters were not retrieved.
- Licences for JohannesDeml and AgX-LUT repositories, Filament's licence, and the Unity Companion License terms were not read directly this session.
- No verified demonstration of a film-quality digital human pipeline (Heretic/Enemies, full MetaHuman LOD0) running on phones; Epic's forum answer says MetaHumans on mobile need mobile render settings and substantial shader changes. — [Epic forum](https://forums.unrealengine.com/t/real-time-metahuman-rendering-on-mobile-devices-ios-android/1198609/3)
