# Stylized characters: what makes them look good, how they are built, shaded and animated, and how to draw them in Filament (15 December 2026)

Evidence labels used below:
- **[read]** = I opened the source (paper pages, spec, article, SDK header) and read the passage.
- **[abstract/snippet]** = only an abstract, search extract or summary was reachable. Do not quote exact wording or numbers from these without opening the original.
- **[project]** = measured or written in this repository, not on the web.
- Everything under "Inferences" is my reasoning, not a sourced fact.

## 1. Perception research: what does it say about mixed realism, and what drives appeal and recognisability?

### Takeaway
Shape decides how realistic and how expressive a face looks. Material, above all the albedo texture, decides appeal and eeriness. A matched stylization level of shape and material gets the best ratings, and strong mismatches get the worst. Separately, mixing realism levels between features of one face (eyes against skin and nose) makes humans look eerie. That second effect is the closest match to the failed first attempt.

### Cited Findings

**Zell et al. 2015, "To Stylize or not to Stylize?" (ACM TOG / SIGGRAPH Asia) [read: pages 1, 2, 5, 6, 10, 11]**
- Design: one actor at 3 shape levels x 3 material levels x 5 expressions, then an extended set of two characters (male, female) with five stylization levels. Artists made the stylized versions by hand. The study used still images rated on scales. — [Zell et al. PDF](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Realism: main effect of shape F(2,42)=113.18, p<0.0001. The cartoon shape was rated least realistic whatever material it wore. — [Zell et al., p.5](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Appeal: main effect of material (F=42.69, p<0.0001) and **no main effect of shape**. The worst combination was realistic material on a cartoon shape (p<0.02 against all others). Cartoon material on a realistic shape was similarly unappealing. — [Zell et al., p.5](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- The "middle" shape was about equally appealing with any material; the authors suggest this is because it was never strongly mismatched. — [Zell et al., p.5](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Realistic material on cartoon and middle shapes was rated most eerie and least familiar. — [Zell et al., p.5](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- **Shader and lighting hardly mattered.** Swapping a sophisticated skin shader for plain Phong, and changing between three lighting set-ups, gave no significant effect on appeal or eeriness. The only effect was a very small one of lighting on realism. The authors conclude that textures influence appearance more than shader parameters. — [Zell et al., p.6](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Smoothing the skin texture raised appeal at little cost in realism. The blur was small: 25 and 50 px on a 4K texture, the larger covering barely 1 cm of the face. **Lips and skin were filtered separately so the edge between them stayed sharp, and the eyebrows were not filtered.** Cartoon and middle shapes preferred the stronger blur. — [Zell et al., p.6](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Discussion: matching levels of geometry and material stylization gave the highest appeal; strong mismatches gave unappealing, eerie characters. Realism on its own is a bad predictor of appeal. The trend of smoothing only holds for mild smoothing. — [Zell et al., p.10](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Expressions look more intense on cartoon shapes, and material has little or no influence there. But a neutral or subtle expression is harder to read on a very stylized face. Anger was rated less appealing and more eerie at every level. — [Zell et al., pp.10-11](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Limits stated by the authors: two base characters, feature-animation styles only, no animated stimuli. — [Zell et al., p.11](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)

**Mixed realism between features of one face**
- Chattopadhyay & MacDorman 2016 (365 participants) split the human face into two feature sets, {eyes, eyelashes, mouth} and {skin, nose, eyebrows}, and changed their realism separately. Reducing consistency lowered familiarity and produced cold, eerie feelings for humans and animals, but not for objects. **[read]** — [Journal of Vision 16(11):7](https://www.evl.uic.edu/documents/journalofvision2016_debaleenac.pdf)
- The same authors' companion study (548 participants) agrees, and found that uncertainty about the category (real or not) did not itself cause eeriness. **[abstract/snippet]** — [MacDorman & Chattopadhyay 2016](https://scholarworks.indianapolis.iu.edu/items/d82b9253-19d7-49a4-87f6-88ea71f80c08/full)
- Seyama & Nagayama 2007 morphed faces between artificial and real. The uncanny valley appeared clearly only when the faces also had abnormal features such as bizarre eyes. Near-realism was necessary but not sufficient. **[abstract/snippet]** — [Scilit record](https://www.scilit.net/publications/ac1b989349b75009de3af18b714e5034)
- Zell et al. summarise earlier work the same way: uncanniness emerges when abnormal facial features appear on highly realistic characters (Seyama & Nagayama 2007; Burleigh 2013), and viewers tolerate proportion changes less on faces that are more attractive and human-like (Green 2008). **[read]** — [Zell et al., p.2](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Review: Kätsyri et al. 2015 found good support for the perceptual-mismatch explanation and no consistent support for the simple "more human = valley" curve. **[abstract/snippet]** — [Frontiers in Psychology 2015](https://www.frontiersin.org/articles/10.3389/fpsyg.2015.00390/full)
- Counter-evidence: Diel & MacDorman 2021 tested competing theories; configural processing predicted 8 of 9 significant effects, perceptual mismatch 6. Mismatch is a strong explanation but not the only one. **[abstract/snippet]** — [PMC8024776](https://pmc.ncbi.nlm.nih.gov/articles/PMC8024776)

**Render style and degree of stylization**
- McDonnell et al. 2012, "Render me Real?": the cartoon renders and the most realistic renders were both more appealing than the styles in between. Removing blinks, gaze or half of the face's motion was unpleasant. **[read in a later paper's summary, not the original]** — [Amadou et al. 2025, arXiv:2509.17803](https://arxiv.org/html/2509.17803v1)
- Fleming et al. 2016 (female **bodies** from scans, not faces): a partly stylized avatar was most appealing, about 34% higher average ratings; none and extreme stylization were lowest. Colour texture and render quality had no significant effect; shape drove the ratings. **[abstract/snippet]** — [paper](https://www.scitepress.org/Papers/2016/56839/56839.pdf), [record](https://ps.is.tuebingen.mpg.de/publications/fleming-grapp-2016)
- Apparent conflict: Fleming says shape drives appeal (bodies), Zell says material does (faces). Different stimuli, so they should not be merged into one rule.

**Avatars of oneself, and recognisability**
- Liu, Haque & Yumak 2025 (22 people, small sample): realistic doubles (MetaHuman) were easier to identify, but cartoon doubles (ReadyPlayerMe) were **more appealing and less eerie**. People were most critical of their own avatar. **[read]** — [arXiv:2509.17748](https://arxiv.org/html/2509.17748v1)
- Recognition drops as stylization grows, while acceptability of the stylization rises. **[abstract/snippet]** — [Rennes/HAL study](https://hal-univ-rennes1.archives-ouvertes.fr/hal-02951833v1)
- Eyebrows may matter at least as much as eyes for recognising familiar faces: removing them hurt recognition more than removing the eyes. **[abstract/snippet]** — [Sadr, Jarudi & Sinha 2003](https://pubmed.ncbi.nlm.nih.gov/12729380/)
- External features (hair, jaw line) gain weight at low resolution; people matching unfamiliar faces did better with external features alone than internal ones alone. **[abstract/snippet]** — [Jarudi & Sinha 2003](https://apps.dtic.mil/sti/pdfs/ADA459650.pdf), [Toseeb et al. 2012](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC3312903/)

### Inferences
- **Diagnosis of the first attempt.** Two separate errors were stacked:
  1. *Inter-feature mismatch:* cartoon-size eyes sat in a face whose lids, nose, ears and lips kept scan anatomy. This is the Chattopadhyay/Seyama condition.
  2. *Shape-material mismatch:* a flat cartoon material sat on a mostly realistic shape. This is one of Zell's unappealing corners.
- **Toon shading cannot rescue it.** Zell found no appeal effect from the shader. Work should go into shape and albedo first, shader last.
- **The eye scale was not the problem.** The 1.66x used is within the range measured on Disney princesses (section 2). What was missing was everything around the eye changing with it.
- **The blur was misused.** Zell's smoothing helped because it was under 1 cm and stopped at feature edges. Blurring a beard or brow edge is the opposite of that.
- **Where likeness should live:** hairstyle silhouette, brow shape, face and jaw outline, beard style, glasses, and skin/hair/eye colour. These are selectable or parametric properties, not scan detail. Evidence supports brows, hair and jaw line; the rest is judgement.
- A cartoon option is well founded for self-avatars, but "does it look like me" will be judged harshly.

### Gaps
- I could not open the originals of McDonnell 2012, Fleming 2016, Seyama 2007, Burleigh 2013, MacDorman 2009, or the Kätsyri text.
- No study was found that warps a real person's scan only in the eyes and measures the result against an artist-made head. The diagnosis is an application of nearby findings.
- No 2024-2026 study was found that varies stylization of photo-based avatars and measures likeness and appeal together.

## 2. Design principles in production, and the style families to choose from

### Takeaway
Production sources agree on order: silhouette and big shapes first, few and deliberate details, proportions pushed as a whole. Public sources give very few hard numbers. The product owner should pick one style family and keep every feature inside it, because the families differ in proportions, hair, skin and eyes together.

### Cited Findings

**Principles**
- Valve, Team Fortress 2 (NPAR 2007) **[read]**:
  - Every character must be identifiable from the silhouette alone; this was used as a test in the concept phase.
  - High-frequency detail is left out where possible.
  - Interior details such as clothing folds echo silhouette shapes.
  - Hand-painted textures hold up better when magnified than photo-based ones, because they are intentional and have no photo artifacts.
  - — [Mitchell, Francke & Eng 2007](https://www.cs.princeton.edu/courses/archive/fall07/cos597B/papers/mitchell-team-fortress.pdf)
- Block in large broad shapes while zoomed out, then medium, then small. Leave "resting" areas without detail, or it turns to noise. Raising the eyes relative to nose and mouth makes a face look older; larger eyes make it look younger. **[read]** — [80.lv, shape language and readability](https://80.lv/articles/character-design-shape-language-and-readability/)
- Stylized anatomy should keep only the landmarks and exaggerate their major shape; tertiary detail is left for the texture. **[read]** — [80.lv, The Allure](https://80.lv/articles/the-allure-texturing-and-animating-stylized-characters/)
- Start from clear, bold shapes, with real anatomy as the base that is then simplified. **[read]** — [80.lv, Julia Pishtar](https://80.lv/articles/sculpting-stylized-characters-tips-from-julia-pishtar/)
- Stay in block-out as long as possible; aim for strong silhouettes and very clean surfaces (Overwatch-inspired character). **[read]** — [80.lv, production tips](https://80.lv/articles/stylized-character-production-tips-and-tricks)
- Polycount critique advice: settle the major planes of the face at low resolution before smoothing anything. **[snippet]** — [Polycount thread](https://polycount.com/discussion/comment/2644451)
- Supercell's Brawl Stars pillars include "iconic simplicity": one clear core idea, not many props. **[read]** — [PocketGamer.biz](http://www.pocketgamer.biz/5-creative-pillars-for-designing-brawlers-in-supercells-brawl-stars/)
- Disney's *Wish* (SIGGRAPH 2024): the look came from simplified geometric forms applied to models, clothing **and** hair together, plus graphic shading. It needed workflow changes in every asset department. **[read: abstract page]** — [SIGGRAPH archive](https://history.siggraph.org/?p=160669)

**Numbers that exist**
- 100 animated characters: pupils and eye openings are mostly 2-3x normal human values. Disney princesses: eyes about 1.5-2.5x, with head size close to normal. Female pupils tend to be about twice male ones. The authors call the analysis cursory. **[read]** — [PMC9068580](https://pmc.ncbi.nlm.nih.gov/articles/PMC9068580)
- Disney Research measured TV characters: shows for younger children have larger heads relative to body (r=-0.724), taller eyes relative to head (r=-0.672) and rounder eyes (r=0.859). Eye spacing showed no significant relation. In their test characters, animators treated head x1.4 and eyes x1.5 as still plausible. **[read]** — [Designing Animated Characters for Children](https://la.disneyresearch.com/wp-content/uploads/Designing-Animated-Characters-for-Children-of-Different-Ages-Paper.pdf)
- Epic's own stylized-MetaHuman tutorial uses Iris Scale about 1.48 and Cornea Size about 0.155 for its example. **[read]** — [Epic documentation](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-texture-and-material-editing)

**Official context for the families**
- Fortnite's art moved from a gritty, realistic, grey-brown look to exaggerated and colourful over years. **[snippet]** — [SVG](https://www.svg.com/1058802/fortnites-evolution-happened-just-how-it-needed-to), talk: [GDC Vault, Developing the Art of Fortnite](https://gdcvault.com/play/1024936/Developing-the-Art-of-Fortnite)
- Overwatch art direction was presented at GDC 2017 and is free to watch. **[article read, video not watched]** — [Game Developer](https://www.gamedeveloper.com/art/video-defining-and-evolving-the-art-direction-of-i-overwatch-i-)
- Memoji is built by choosing features (skin tone, hairstyle, eyes and so on), not by deforming a scan. **[read]** — [Apple Support](https://support.apple.com/en-us/111115)

### Style families (my synthesis; technical difficulty is inference)

| Family | What defines it | Likeness to a person | Difficulty in Filament | Main risk |
|---|---|---|---|---|
| A. Feature-animation 3D (Pixar/Disney-like) | Large eyes (1.5-2.5x), small simple nose, soft skin, sculpted hair masses, real lids and lash shape | Good | Shader medium; **art highest** | Any scan-like leftover shows at once |
| B. Hero-shooter (Fortnite/Overwatch-like) | Near-human proportions, clean planes, sharper jaw and brow, painted albedo, chunky hair locks | Best of the five | Shader low-medium; art high | Drifts toward "bad realism" if details stay human |
| C. Vinyl toy (Memoji-like) | Round simple head, separate brow/hair/beard pieces, smooth plastic-like skin, no pores | Medium; by chosen parts | **Lowest overall** | Generic or childish look |
| D. Anime (VRoid/Genshin-like) | Flat two-tone shade, drawn eyes, tiny nose, outlines, hair strips | Low | Shader medium (outline, face shadow map); art medium | Weak likeness; front-view mouth needs its own shapes |
| E. Low-poly / Supercell-like | Big head, few large shapes, baked light in the texture | Low-medium | Lowest shader cost | Too little facial resolution for detailed lip sync |

### Reference pages per style (links only)
- **A:** [SIGGRAPH: Character Stylization in Disney's Wish](https://history.siggraph.org/?p=160669), [Zell et al. Figure 1, stylization levels of one face](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf), [80.lv: Disney characters with Danny Mac](https://80.lv/articles/creating-disney-characters-with-danny-mac)
- **B:** [Overwatch heroes](https://overwatch.blizzard.com/en-us/heroes/), [80.lv: the character art of Overwatch](https://80.lv/articles/the-character-art-of-overwatch), [80.lv: Overwatch's Vendetta](https://80.lv/articles/character-artist-shares-how-overwatch-s-vendetta-was-sculpted-and-textured), [Kotaku: the art of Fortnite](https://kotaku.com/the-art-of-fortnite-1824067330)
- **C:** [Apple: Use Memoji](https://support.apple.com/en-us/111115), [Meta avatars update](https://www.meta.com/blog/meta-avatar-puma-new-body-shapes-hair-clothing-textures/)
- **D:** [VRoid Studio on Steam](https://store.steampowered.com/app/1486350), [VRM MToon](https://vrm.dev/en/vrm1/mtoon), [Genshin-style shader in Unreal](https://80.lv/articles/breakdown-setting-up-a-genshin-impact-style-shader-in-unreal-engine-5)
- **E:** [Brawl Stars](https://supercell.com/en/games/brawlstars/), [Airborn Studios: Brawl Stars](https://airbornstudios.artstation.com/projects/8lDxKE)
- **Bearded or older male, stylized:** [80.lv: grumpy old man](https://80.lv/articles/stylized-3d-portrait-of-a-grumpy-old-man-with-character/), [80.lv: stylized portraits guide](https://80.lv/articles/stylized-portraits-with-zbrush-substance-3d-a-quick-guide/)

### Inferences
- For "a cartoon character seen in a game", **B, or a blend of A and B, fits the request best.** C is the safest to reach good quality. D and E match the words less and lose more likeness.
- Show the user one reference picture per family and get a choice before modelling. "Cartoon" alone does not say which.

### Gaps
- No public style guide from Epic, Blizzard, Riot or Pixar with head-to-eye ratios, eye spacing or nose/mouth sizes was found. The only numbers are those above.
- The "70/30" big/medium/small rule often quoted by artists could not be traced to a solid source.
- GDC talk videos were not watched. Supercell's and Apple's rendering pipelines are not documented publicly, as far as I found.

## 3. Recipes: eyes, brows, hair, beard, lips, teeth, skin, clothes. Why do warped scans look bad?

### Takeaway
Every visible part is designed as a clean separate shape with its own crisp edge: lash mass, brows, hair clumps and beard are geometry or sharply painted shapes, never blurred photo masks. Hair fails in two opposite ways, too many strands (messy) and too few (clay), and the first attempt hit the second.

### Cited Findings

**Hair**
- Order: break the reference into chunks, block them out, check the silhouette against the concept, only then add strands on top. **[read]** — [80.lv, stylized hair guide](https://80.lv/articles/guide-sculpting-stylized-hair-in-zbrush/)
- The same guide: too many strands look messy, **too few look clay-like**; keep curves clean, since wobbly lines hurt appeal; add variation and asymmetry; don't duplicate strands. It advises against freehand clay brushes for strands because they spoil the clean geometry. **[read]** — [80.lv](https://80.lv/articles/guide-sculpting-stylized-hair-in-zbrush/)
- Big shapes define the silhouette, medium shapes are the clumps inside them, small shapes are finer strands that sit in or break away from the clumps. **[snippet]** — [CG Cookie / Danny Mac](https://cgcookie.com/articles/how-to-model-hair-in-blender)
- Highlight: paint a flow map following each lock and add small strands to the normal map, which makes the broken "zig-zag" band. In that character only the hair used anisotropy. **[read]** — [80.lv, anisotropic hair](https://80.lv/articles/stylized-character-breakdown-sculpting-in-zbrush-anisotropic-hair)
- Texture: root-to-tip gradient in albedo and roughness, AO fill, then painted strands that break the gradient. **[read]** — [80.lv, same article](https://80.lv/articles/stylized-character-breakdown-sculpting-in-zbrush-anisotropic-hair)
- Paint some hair colour onto the scalp and face texture so the hair blends into the skin. **[read]** — [Epic documentation](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-texture-and-material-editing)

**Eyes, lids, lashes**
- Iris pushed inward, cornea pulled out to a smooth dome. **[snippet]** — [3D World](https://www.pressreader.com/australia/3d-world/20171004/283089889341778)
- Thicken the upper lid first: it stands for the lashes and gives the eye volume. Male characters usually get a thick upper lid line with a pointed outer edge and no separate lashes. Do not use pure white for the eye white. **[snippets from drawing tutorials]** — [Clip Studio Tips](https://tips.clip-studio.com/en-us/articles/6626), [character-art book extract](https://issuu.com/diego_h64/docs/0823047709bama/18)
- Epic's stylized example exaggerates iris colour and replaces the eye-white's normal map with a flat one. **[read]** — [Epic documentation](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-texture-and-material-editing)
- In the anime toolchain the iris and the highlight are separate textures. **[snippet]** — [example VRoid iris set](https://booth.pm/en/items/7554499)
- Eyes are the exception to matte materials: keep them glossy. **[read]** — [80.lv, production tips](https://80.lv/articles/stylized-character-production-tips-and-tricks)

**Brows, lashes, beard as geometry**
- Common practice is separate objects: brows and lashes with a thickness modifier, brows snapped onto the face. **[snippets]** — [Blender Nation, Amber bust](https://www.blendernation.com/2020/10/07/behind-the-scenes-amber-bust/), [Packt, stylized mesh eyebrows](https://packtpub.com/en-in/product/sculpting-the-blender-way-9781801073875/chapter/chapter-9-creating-teeth-eyebrows-and-hair-9/section/creating-stylized-mesh-eyebrows-with-modifiers-ch09lvl1sec79)
- Asset sizes seen on sale: one real-time cartoon man has about 12,000 triangles of beard, 2,200 of brows, 320 of lashes; one simple cartoon beard pack runs from about 50 to 1,000 vertices and may need refitting to another head. **[snippets]** — [CGTrader A](https://www.cgtrader.com/3d-models/character/man/pbr-realtime-cartoon-character-game-hair), [CGTrader B](https://www.cgtrader.com/3d-models/character/man/cartoony-beards-pack)
- Roblox treats separate brows and lashes as accessories on the head. **[read]** — [Roblox head specifications](https://create.roblox.com/docs/en-us/art/characters/head-specifications.md)

**Skin**
- Epic's recipe to turn a realistic face texture into a stylized one **[read]** — [Epic documentation](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-texture-and-material-editing):
  - remove moles, veins and noise but **keep the broad pigment variation**
  - refine the lip contour and the lids
  - darken and warm the creases using the cavity map
  - raise roughness (less gloss on forehead, lips, ears), turn off pore normals, add a soft fresnel fuzz
- Colour zones of light skin: forehead whitish-golden, middle third reddish, lower third bluish/greenish/grey. Often barely visible in life, stronger in men because of the beard area. Gurney warns that these are general rules with many exceptions. **[read]** — [James Gurney](https://gurneyjourney.blogspot.com/2008/05/color-zones-of-face.html)
- In a hand-painted look the albedo matters most; AO and object-space normals are turned into a starting gradient and painted over. **[read]** — [80.lv, production tips](https://80.lv/articles/stylized-character-production-tips-and-tricks), [80.lv, Arcane-style character](https://80.lv/articles/creating-a-game-ready-character-with-an-arcane-aesthetic)
- Avoid near-black painted shadows and very bright painted highlights; leave highlights to the engine. **[read]** — [80.lv, tips and tricks](https://80.lv/articles/building-stylized-characters-for-games-tips-and-tricks)
- Colour variation at equal lightness (hue shift only) keeps the light structure intact. **[read]** — [80.lv, Arcane-style character](https://80.lv/articles/creating-a-game-ready-character-with-an-arcane-aesthetic)

**Why warping a realistic template breaks**
- Epic, on fitting its own realistic topology to a stylized head: the automatic solve loses detail around eyes, ears, lips and mouth; **the eyes may not close fully or evenly and need manual correction**; exaggerated ears and the philtrum stretch the UVs; heavily stylized characters do not match the import and need hand work. **[read]** — [Epic, geometry and rig](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-character-geometry-and-rig-creation), [Epic, tutorial](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-tutorial)

### Inferences

**Why the warped scan looked bad**
- A smooth space warp changes size and position, never design. Lid thickness, nostril shape, ear folds and lip corners keep human frequency and asymmetry, only larger.
- Every capture error (shadow, missing hair) becomes part of the character. A designed head takes only numbers and choices from the person.
- A runtime warp also leaves no point at which an artist approves the result.

**Proposed build recipe (starting values are mine; tune by eye against references)**
- **Head:** one or a few artist-made heads with the 52 ARKit-named shapes sculpted on them. The person only moves a small set of bounded sliders (face width, jaw, nose size, mouth width, eye tilt, brow height).
- **Eye:** spherical eyeball, iris 1.3-1.6x human, recessed iris or parallax, darker top of iris under the lid, soft shadow of the upper lid across the white, off-white sclera, one designed highlight.
- **Lid and lash:** upper lid with real thickness, a dark lash shape as one tapered mesh that thickens toward the outer corner, morphing with the blink. No single human hairs.
- **Brow:** one solid tapered mesh per side following `browInnerUp`/`browDown`/`browOuterUp`, chosen from 6-10 shapes by thickness and arch measured on the person.
- **Hair:** a library of designed cuts of 15-40 tapered clumps, separate scalp colour, chosen by length, parting, curl and hairline. Never the scan mesh. Recolour from the measured hair colour.
- **Beard:** stubble = a crisp-edged tint painted on the head's UVs; short/full beard and moustache = clump meshes bound to the jaw. Choose a style, do not threshold the photo.
- **Mouth:** simple lip form with a clear edge, upper teeth as one clean strip with little separation, dark soft interior, tongue as one shape.
- **Bust:** always a garment (T-shirt, hoodie, collar). It gives silhouette, hides the neck cut and adds colour. Zell's stimuli were also clothed.

### Gaps
- Pixar's and Blizzard's own eye and hair methods were not found in text form. The eye recipe rests on general tutorials.
- No source gives clump counts for stylized hair; the 15-40 range is my estimate.

## 4. Shading: what stylized games do, and what Filament can draw on iPhone 13 and Galaxy A56

### Takeaway
All the needed effects (warped diffuse ramp, coloured terminator, rim, MatCap, painted highlights, optional outline) fit in Filament's `lit` model with `customSurfaceShading`, or in `unlit`. They cost no more than the materials the project already runs well above 30 fps. Rendering is not the bottleneck; art is.

### Cited Findings

**What stylized games do**
- TF2 **[read]** — [Mitchell et al. 2007](https://www.cs.princeton.edu/courses/archive/fall07/cos597B/papers/mitchell-team-fortress.pdf):
  - Half Lambert: `0.5 * N·L + 0.5`, used as the lookup into a small 1D ramp, so the dark side keeps its shape.
  - The ramp is **not a hard step**: greyscale on the lit side, cool on the shade side, a thin **reddish band at the terminator**. Shadows go to cool colour, not black.
  - Rim: a broad Phong lobe masked by `(1 - N·V)^4`, plus ambient light that appears only on upward-facing normals.
  - Silhouettes are emphasised with rim light, not dark outlines.
- Valorant **[read]** — [Riot, Valorant shaders](https://www.riotgames.com/en/news/valorant-shaders-and-gameplay-clarity):
  - One styled light. N·L goes through a gradient texture (Gradient Lambert).
  - Subsurface scattering is **faked**: the skin's gradient turns red toward the shade, plus a red underglow away from bright light, masked by vertex colour to save a texture.
  - Four textures per character; 128 shader instructions at high quality, 84 at low.
- Genshin-style face shadow: a painted or distance-field texture stores at which light angle (0-180 degrees) each face pixel falls into shade, so the face shadow is always a clean designed shape. Mirrored for the other side. **[read, community re-creation]** — [URPSimpleGenshinShaders](https://github.com/NoiRC256/URPSimpleGenshinShaders)
- MToon 1.0, the open VRM standard **[read]** — [specification](https://raw.githubusercontent.com/vrm-c/vrm-specification/master/specification/VRMC_materials_mtoon-1.0/README.md):
  - `shading = N·L + shift`, `s = linearstep(-1+toony, 1-toony, shading)`, `color = lerp(shadeColor, litColor, s) * light`
  - ambient light is flattened toward one value with weight 0.9 by default
  - rim: `saturate(1 - N·V + lift)^power`, plus a MatCap looked up with the view-space normal
  - outline: second draw of the mesh with **front-face culling**, pushed out by a width in metres or as a share of screen height, with a width mask

**What Filament offers**
- `customSurfaceShading` works only with the `lit` model. The function runs once per light that may affect the fragment, also for fully shadowed fragments, and receives light colour, direction, `NdotL`, attenuation and shadow visibility. **[read]** — [Filament Materials Guide](https://google.github.io/filament/main/materials.html)
- It returns direct light only; image-based light is computed by the engine. The project's `toonskin.mat` already corrects for this by adding a flattened-ambient difference through `postLightingColor`. **[project]** — `avatar-prototype/filament_renderer/materials/toonskin.mat`
- Also available: `subsurface`, `cloth`, `unlit` models, anisotropy, clear coat, sheen. **[read]** — [Materials Guide](https://google.github.io/filament/main/materials.html)
- Documented relative costs **[read]** — [Materials Guide](https://google.github.io/filament/main/materials.html):
  - clear coat doubles the cost of specular computation
  - anisotropy is slightly more expensive than the standard model
  - normal maps add runtime cost
  - cloth costs more when `subsurfaceColor` is used
  - the `low` quality setting is the default on mobile
- `MaterialInstance` exposes `setCullingMode` and full stencil control, so an inverted-hull outline and eyes/brows drawn through hair are possible. `View` has bloom, ambient occlusion, MSAA, TAA and dynamic resolution. Tone mappers include Linear, PBR Neutral, AgX, ACES and a tunable Generic one. Standard morphing allows up to 256 targets. **[read: SDK headers in this repo]** — `avatar-prototype/assets/filament/filament/include/filament/{MaterialInstance,View,ToneMapper,MaterialEnums}.h`
- No MToon or VRM material for Filament was found in two searches. MIT-licensed ports for other engines exist and can be translated. **[snippet]** — [babylon-mtoon-material](https://github.com/noppefoxwolf/babylon-mtoon-material)

**Cost on the two phones**
- The realistic avatar with skin, eye, mouth and lash materials, AO and soft shadows already runs at **[project measurement, December 2026]** — `avatar-prototype/README.md`:
  - iPhone 13: 59.5 fps on screen at full resolution, lowest second 53; 15.7 ms per frame off-screen at 1170x2532
  - Galaxy A56: 80.8 fps on screen, 104.3 fps with plain PCF shadows instead of soft ones
- Galaxy A56 GPU (Xclipse 540): Wild Life Unlimited about 5,132 points. **[read]** — [Notebookcheck](https://www.notebookcheck.net/Samsung-Xclipse-540-Benchmarks-and-Specs.1006191.0.html). iPhone 13 GPU: about 9,930. **[snippet]** — [Notebookcheck](https://www.notebookcheck.com/Apple-A15-GPU-4-Core-Grafikkarte-Benchmarks-und-Spezifikationen.582214.0.html)
- Arm measured bloom at about 3 ms on a mobile GPU, in Unity, in 2018. **[snippet; old, other engine]** — [Arm blog](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/post-processing-effects-on-mobile-optimization-and-alternatives)

### Inferences

| Effect | How in Filament | Cost (estimate) | Use for |
|---|---|---|---|
| Warped diffuse ramp | 1D texture or `smoothstep` in `surfaceShading` | Very low | All styles |
| Red terminator / fake scattering | Colour in the ramp; mask in vertex colour | Very low | A, B, C skin |
| Rim light | `pow(1-NoV, n)` times upward normal in `postLightingColor` | Very low | A, B |
| MatCap | One texture lookup by view-space normal | Low | C; hair and eye gloss |
| Hair highlight band | Built-in anisotropy, or a shifted painted band | Low | A, B, D |
| Flattened ambient | Spherical-harmonics difference, as in `toonskin.mat` | Very low | All |
| Outline | Second renderable, front culling, vertices pushed along **smoothed** normals | Doubles those meshes' vertex work | D only |
| Face shadow map | One texture plus head direction as a parameter | Low | D |
| Soft (PCSS) shadow | Existing | Largest known item on A56 | Swap for PCF if needed |

- **Keep the light soft.** Styles A-C should use TF2's approach (tightened but continuous ramp). A hard two-tone step belongs to D.
- **Outline caution:** hull outlines must follow the same blendshapes, and need separate smoothed normals. Skip them unless D is chosen.
- **Tone mapping:** filmic curves dull painted colours. Try PBR Neutral or Linear for the cartoon look, and judge on the phones.
- Hair clump meshes at tens of thousands of triangles should not be a problem on either phone, but must be measured. Opaque or alpha-masked clumps avoid sorting and blending cost.
- The current toon materials are a usable base. Improve them after the models exist.

### Gaps
- No published Filament timings for toon materials, bloom or AO on these two GPUs; they need measuring with the project's existing tools.
- Epic has not published Fortnite's character shader, as far as I found.
- The text of Filament's `subsurface` section came through empty, so its exact behaviour is not quoted here.

## 5. Facial animation: how should the 52 shapes behave on a stylized face?

### Takeaway
Sculpt the 52 shapes on the stylized head itself, with the same names, so the existing drivers keep working. Do not simply turn the gains up: in the one direct study found, viewers preferred **reduced** motion on cartoon characters. Clean key poses (full lip closure, full blink, readable smile) matter more than amplitude.

### Cited Findings

**Amplitude**
- Hyde et al. 2013 scaled facial motion in 10% steps up to 40% above and below the original. Realistic characters were liked more with exaggerated motion, **cartoon characters with damped motion**. **[abstract/snippet]** — [CMU record](https://kilthub.cmu.edu/articles/journal_contribution/Perceptual_Effects_of_Damped_and_Exaggerated_Facial_Motion_in_Animated_Characters/6470309/1)
- Fits with Zell: the same expression already reads as more intense on a cartoon shape. **[read]** — [Zell et al., p.10](https://ls7-gv.cs.tu-dortmund.de/publications/2015-stylize.pdf)
- Standard retargeting assumes source and target faces have similar proportions; when eye or mouth size and position differ, the animation becomes implausible. A 2026 method works on local patches, but is slow (24 ms per inference) and can miss full eye closure. **[read]** — [arXiv:2601.08429](https://arxiv.org/html/2601.08429v1)

**Sculpting the ARKit set on cartoon faces (practitioner guide) [read]** — [ARKit shapes guide](https://docs.google.com/document/d/1L03xvTlsa8pJmjsbOZkJW3U2g-8DnJ4M-kelE4ktKdA/mobilebasic)
- Move small parts (mouth corners, lower lids), not the whole cheek.
- `mouthClose` has to be built from `jawOpen`, and only works together with it.
- Limit how far the jaw opens on a small stylized chin, or the face distorts.
- For big eyes, `eyeWide` may not reveal enough white; shrinking the iris slightly inside that shape helps.
- The iris can poke through the lid during a blink; check or hide it.
- Raising the mouth corners can lift the whole mouth; lower the centre slightly to compensate.
- Split left/right shapes with a gradient that adds up to one.
- `noseSneer` also lowers the brows; leave room so it does not stack with `browDown`.
- Test every combination, not only single shapes.

**Blinks**
- Trutoiu et al. (CMU/Disney Research) compared blink curves on a realistic and a cartoon head **[read]** — [Modeling and Animating Eye Blinks](https://la.disneyresearch.com/wp-content/uploads/Modeling-and-Animating-Eye-Blinks-Paper.pdf):
  - blinks taken from human data, closing fast and opening slowly, with **full closure**, were rated most natural on both
  - next came asymmetric ease-in/ease-out; symmetric linear was worst
  - preferred length: **7 frames at 30 fps (about 233 ms) for the cartoon**, 9 frames (300 ms) for the realistic head; the difference between 7 and 9 was not significant overall
  - how the lower lid moved made no difference
- Animators place blinks on fast head turns, and take about 3-4 frames for a gaze shift. **[snippets]** — [Bloop Animation](https://www.bloopanimation.com/blinking-animation/), [Animation Mentor](https://www.animationmentor.com/blog/tutorial-animate-blinks-eye-movement/)

**Lip sync rules (JALI, SIGGRAPH 2016) [read]** — [JALI paper](https://dgp.toronto.edu/~elf/JALISIG16.pdf)
- M, B, P must close the lips. S, Z, SH, CH, J narrow the jaw greatly.
- Repeated visemes are treated as one continuous shape.
- Rounded sounds (UW, OW, W, SH, CH, J) start early and take over the neighbours' lip shape, except next to labiodentals and bilabials.
- Tongue-only sounds (L, N, T, D, G, K, NG) do not change the lips.
- Each shape starts about 120 ms before its sound and ends about 120 ms after; lip-rounding uses 150 ms.

### Inferences
- **Keep the drivers, change the sculpts.** The style belongs in the shapes, not in the input curves.
- **Suggested start:** gain 1.0 for all; then try 0.8-0.9 on brows and cheeks, and compare with 1.0 and 1.2 in a blind side-by-side. Keep `eyeBlink`, `mouthClose` and lip-press at full range with a guaranteed contact.
- **Noise shows more.** Big eyes magnify small jitter in gaze and lids. Use a dead zone and slightly stronger smoothing there, while keeping blinks and M/B/P sharp.
- **Corrective shapes worth sculpting first:** blink + smile, blink + look up/down, jawOpen + smile, jawOpen + funnel/pucker, left + right corner pull.
- **Squash and stretch:** small and only inside the shapes (cheeks rise and the face shortens slightly on a smile; the face lengthens on a wide jaw). No global scaling.
- **Neutral pose:** Zell found neutral hard to read on very stylized faces, so sculpt the resting face with a slight friendly set of the mouth and lids.

### Gaps
- Hyde et al. was read only as an abstract; effect sizes and how cartoony its character was are unknown. One study should not fix the gain; test it.
- No research was found on blendshape gains for photo-based stylized avatars, or on the right number of mouth shapes for cartoon lip sync.

## 6. Quality checklist: accept or reject a cartoon avatar

### Takeaway
Judge shape first, in grey and as a black silhouette, then albedo, then light, then motion. One failed "stop" item rejects the avatar. Thresholds are proposals built on the findings above, not published standards.

### Cited Findings
- Silhouette-only identification was a real acceptance test in production at Valve. **[read]** — [Mitchell et al. 2007](https://www.cs.princeton.edu/courses/archive/fall07/cos597B/papers/mitchell-team-fortress.pdf)
- Epic checks base colour under large soft lights, then specular, normal and scattering under a three-point set-up with the tone mapper off. **[read]** — [Epic documentation](https://dev.epicgames.com/documentation/metahuman/metahuman-stylized-character-texture-and-material-editing)
- Roblox checks a head with five actions: left and right blink, mouth open, happy, sad. **[read]** — [Roblox head specifications](https://create.roblox.com/docs/en-us/art/characters/head-specifications.md)

### Inferences

**Stop items (any one rejects)**
1. **One style level.** Cover the eyes: do the nose, ears and lips still look like a human scan? Cover the rest: do the eyes belong to another character? If yes, reject.
2. **No photo leftovers.** No baked shadow, pore, stubble noise or blurred mask in the albedo.
3. **Every colour edge is deliberate.** Lip, brow, beard and hairline edges are crisp at 100% zoom.
4. **Hair is a haircut.** The style can be named ("side part", "bob"); separate tapered clumps are visible; no holes, torn pieces or a single lump.
5. **Eyes close fully** with no gap or iris poking through, and lips touch on M/B/P.
6. **Clothed bust.** No bare shoulders or visible neck cut.

**Shape (grey material, front, 3/4, profile)**
7. The black silhouette is recognisable, with one clear main idea (hair, jaw, beard or glasses).
8. Big, medium and small shapes are distinguishable, with calm areas between.
9. The upper lid has thickness and a lash line. Brows are solid shapes with a clear direction.
10. Profile holds up: nose, lips and chin form a designed line.
11. Left and right are clean; asymmetry is intentional.

**Colour and light**
12. Grey-scale version: face lighter or darker than hair and clothes, eyes the strongest contrast.
13. Skin has broad warm/cool variation, not one flat tone.
14. Shade is coloured (warm terminator, cool or deep skin tone), never grey or black.
15. Looks right in all three existing scenes, and for light and dark skin and hair.
16. A highlight is present in both eyes at every head angle the app uses.

**Likeness**
17. People who know the person pick the avatar out of 4-5 others clearly better than chance. Test on the eight available captures, with consent.
18. Hair style, hair colour, brow shape, beard style, skin tone and glasses match the photo.

**Motion (video: expressive speech, head turning both ways)**
19. The five Roblox actions read clearly at phone size.
20. All pairs of strong shapes pass without cracks, clipping or collapsed lips.
21. Blink about 200-300 ms, closing faster than it opens.
22. No visible jitter in gaze, lids or brows at rest.

**Technical**
23. At least 30 fps for 3 minutes on iPhone 13 and Galaxy A56 (the project's own threshold); target 60.
24. Phone image matches the Mac preview.

**Process advice**
- Put the result next to two reference pictures of the chosen family and ask "could this be from the same game?".
- Show the user a **grey model in three views before any texture work**. The first attempt's faults were visible at that stage.
- Accept on several people, not the best one. Use at least one with long hair, one bearded, one with glasses and one with dark skin.

### Gaps
- No published acceptance rubric for stylized avatars was found.
- Whether an on-device selection from a part library reaches enough likeness is not answered by these sources; it needs the test in item 17.
