# Ready-made 3D hair asset libraries that can be shipped inside a commercial mobile avatar app (state as of 10 December 2026)

Reading notes for the report writer:
- Everything below was checked on 2026-12-10 unless another date is given.
- "Primary, fetched" means the licence page itself was read. "Via search snippet" means the page could not be opened directly (Epic's sites, blender.org, vroid.com returned HTTP 403 / a bot check) and the wording comes from search-engine excerpts of that page or from a secondary article. Treat those as lower confidence.
- Central criterion throughout: commercial use AND redistribution inside a shipped iOS/Android app that does not use Unreal Engine.

## 1. MakeHuman / MPFB2 hair assets: are they CC0, how many, what quality?

### Takeaway
The bundled ("system") hair and the community pack "Hair 01" are CC0 (35 hairstyles in total, usable and redistributable with no attribution), but the two larger/higher-quality community packs "Hair 02" and "Hair 03" are CC-BY, so they need attribution. Quality is described by the project itself as "mostly low-poly and stylized" for the CC0 pack; the community site wound down its services in October-November 2026, so the packs should be downloaded and the licence pages archived now.

### Cited Findings
- Licence page wording (primary, fetched): "All core assets are shared under Creative Commons, CC0"; "you are free to do as you see fit with the asset or derivates of the assets"; "You do not need to pay anything, include any copyright notices nor give attribution." — [MakeHuman licence page](https://static.makehumancommunity.org/about/license.html)
- The software itself is separately licensed (GPL for MPFB, AGPL for MakeHuman); this concerns the code, not the CC0 assets — [MakeHuman licence page](https://static.makehumancommunity.org/about/license.html)
- System assets pack (CC0, 267 MB for the whole pack) contains 10 hair assets: afro01, bob01, bob02, braid01, long01, ponytail01, short01, short02, short03, short04 — [MakeHuman system assets pack](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html)
- "Hair 01" pack (CC0, 217 MB) contains 25 hairstyles, described as "mostly low-poly and stylized hair": 4 by Cortu (shaggy, short messy, straight bangs, "strawberry cloud"), 4 by culturalibre, 4 braids/buns by Elvaerwyn (double braid, french braid variation, reverse french braid bun, unkempt french braid), 1 by Faydaen, 1 anime hair, 1 bob cut, 1 long (o4saken_long01), 1 hair bun, 2 by sonntag78 (with headband, "junglebook"), 6 bobs by MargaretToigo (blunt/curled-under/inverted, each with and without bangs). Every listed asset is CC0 — [Hair 01 pack page](https://static.makehumancommunity.org/assets/assetpacks/hair01.html)
- Pack index (primary, fetched) lists by licence: CC0 — Hair 01, System hair materials 01 and 02 (extra materials/colours for system hair), Hair editor functional pack ("hair and fur styles for the hair editor"), Bodyparts 05 (beards and moustaches), Eyebrows 01 (high-res eyebrows by Mindfront), Eyelashes 01. CC-BY — Hair 02 ("mostly high-poly hair by Elvaerwyn"), Hair 03 ("alpha 7 hair adaptations and miscellaneous hair"), Bodyparts 06 (beards and moustaches). The index gives no hairstyle counts or sizes for Hair 02/03 — [MakeHuman asset packs index](https://static.makehumancommunity.org/assets/assetpacks/index.html)
- Conflict to note: a search-engine summary of the same index placed Hair 02 and Hair 03 under a CC0 heading; the direct read of the index puts them under "Mesh assets (CC-BY)". The direct read is the more reliable one, but each pack page should be opened before use — [MakeHuman asset packs index](https://static.makehumancommunity.org/assets/assetpacks/index.html)
- CC-BY assets carry the normal attribution obligation; the project's FAQ says stating where the model was downloaded is etiquette, not a legal requirement — [MakeHuman FAQ on CC-BY assets](https://static.makehumancommunity.org/oldsite/faq/what_do_i_need_to_do_when_i_use_a_ccby_asset.html)
- Site status: news headlines on the home page read "Community services shut down" (2026-10-21) and "Community is moving to discord" (2026-11-08); the asset packs are stated to be unaffected — [MakeHuman community home](https://static.makehumancommunity.org)
- Precedent for redistribution: a third-party web product publishes a "CC0 hairstyle sources" notice for a hair library built from MakeHuman Hair 01, MakeHuman system assets, an OpenGameArt "toon dread ponytail" by tiko479 and Quaternius characters, stating "All included hairstyles are listed as CC0 by these source pages" — [third-party hair library LICENSE.txt](https://app.cinevva.com/blog/hair/library/LICENSE.txt)

### Inferences
- CC0 set that can be shipped with zero obligations: 10 system + 25 Hair 01 = 35 hairstyles, covering afro, bobs, braids, buns, ponytail, long and several short cuts. Coverage of men's short styles is thin (short01–04 plus a few), and of tightly curled/coily hair very thin (afro01 only).
- Hair 02/03 can also be shipped commercially (CC-BY allows it) provided an attribution screen/credits file lists each author; that is an operational cost, not a legal blocker.
- MakeHuman hair assets are polygon meshes with alpha-mapped textures fitted to the MakeHuman base mesh (the pack page lists them as type "clothes"), i.e. the "cards/shell with alpha" family, which is the right family for 60 fps on a phone. This is from general knowledge of the format, not from a page read in this research; polygon counts were not published on the pack pages and must be measured after download.
- Because the hair is authored on the MakeHuman head, fitting to a different head mesh needs a one-off registration (wrap/offset) per hairstyle.

### Gaps
- Number of hairstyles and polygon counts in Hair 02 and Hair 03: the pack pages were not opened; counts are not on the index.
- Per-asset polygon counts and texture resolutions for any pack: not published; must be measured.
- Whether the "Hair editor" pack styles are particle/curve grooms (Blender-only) or meshes: not verified.
- Whether the download mirrors stay online after the community shutdown: not verifiable; the home page only says packs were unaffected as of the notices.

## 2. MetaHuman (Epic Games): can the hair grooms be used in a non-Unreal mobile app?

### Takeaway
Since Unreal Engine 5.6 (June 2025) MetaHuman falls under the standard Unreal Engine EULA and Epic's FAQ says MetaHuman characters and animation may be used "across all engines and creative software", free below USD 1 million annual gross revenue and with an Unreal Engine seat licence above it; no 5% royalty applies. However, Epic's EULA text itself could not be opened (bot check), so the exact scope for hair grooms used on their own, and the standalone-redistribution wording, could not be verified from the primary text.

### Cited Findings
- Epic's licence FAQ wording, via search snippet (page not directly fetchable): "The Unreal Engine EULA provides for MetaHuman characters and animation to be used across all engines and creative software, subject to applicable terms." — [metahuman.com/license](https://www.metahuman.com/license)
- Same FAQ, via search snippet: "From Unreal Engine 5.6, your use of MetaHuman is included under the terms of your existing Unreal Engine license." — [metahuman.com/license](https://www.metahuman.com/license)
- Same FAQ, via search snippet: "If you make over $1 million USD in annual gross revenue and render MetaHuman characters and animation outside of Unreal Engine, you'll need an Unreal Engine seat license"; below the threshold it is free — [metahuman.com/license](https://www.metahuman.com/license)
- Same FAQ, via search snippet: "MetaHuman characters and animation are classed as Non-Engine Products under the Unreal Engine EULA", so runtime use in another engine does not trigger the Unreal royalty — [metahuman.com/license](https://www.metahuman.com/license); same reading in [Licenseware wiki, retrieved 2026-10-08](https://wiki.licenseware.io/wiki/twinmotion-realityscan-and-metahuman-licensing/)
- Seat price reported by trade press at the time of the change: USD 1,850 per seat per year; "Exporting characters to other engines carries no 5% revenue cut"; characters, clothing and animations may be sold on Fab — [Digital Production, 2025-06-05](https://digitalproduction.com/2025/06/05/metahumans-graduate-ready-for-unity-godot-and-the-fab-cash-register.md); headline confirmation in [CG Channel, June 2025](https://www.cgchannel.com/2025/06/you-can-now-sell-metahumans-or-use-them-in-unity-or-godot/)
- The old MetaHuman Creator EULA still governs the cloud version on Unreal Engine 5.5 or earlier; the Unreal Engine EULA applies from 5.6 onward (via search snippet) — [Epic MetaHuman Creator EULA page](https://www.unrealengine.com/eula/mhc)
- AI restriction history, via search snippet of Epic's change log: EULA update 21 (June 2025) "Adds a restriction on use of MetaHuman digital characters and animation curves with AI or similar technologies"; update 22, dated 30 October 2026, removes the Section 6(e) limits on using the Licensed Technology as generative-AI training/prompt input and on using MetaHuman characters and animation curves to build databases or train or test AI/ML — [Unreal Engine EULA change log](https://www.unrealengine.com/eula-change-log/unreal); Epic's announcement: developers "can now choose to train AI models on their UE and MetaHuman projects" — [Epic blog](https://www.unrealengine.com/ue-devs-can-now-choose-to-train-ai-models-on-their-projects)
- Conflict: search excerpts of the MetaHuman FAQ still show the older wording ("you may not use MetaHuman characters or animation curves to build or enhance any database or train or test artificial intelligence, machine learning...") — [metahuman.com/license](https://www.metahuman.com/license); contradicted by [Unreal Engine EULA change log](https://www.unrealengine.com/eula-change-log/unreal). Which text is live could not be confirmed.
- Content obtained under the older licence: "MetaHuman Content acquired under the older Content License addendum" may only be used as UE-Only Content (secondary source) — [Licenseware wiki](https://wiki.licenseware.io/wiki/twinmotion-realityscan-and-metahuman-licensing/)
- Fab marketplace assets are not affected by the October 2026 AI change; sellers can still apply the "NoAI" tag — [Epic blog](https://www.unrealengine.com/ue-devs-can-now-choose-to-train-ai-models-on-their-projects)
- A developer forum thread titled "Shipping MetaHuman characters (incl. grooms and outfits) in a commercial Unity game: our reading of the UE EULA" exists; a search excerpt shows the poster's own reading that seats are needed only for users who access Unreal Engine itself. This is a developer's interpretation, not Epic's text, and the thread could not be opened — [Epic developer forum thread](https://forums.unrealengine.com/t/shipping-metahuman-characters-incl-grooms-and-outfits-in-a-commercial-unity-game-our-reading-of-the-ue-eula/2872722)
- One secondary guide claims marketplace distribution of MetaHuman assets requires the new .mhpkg package format; not corroborated elsewhere — [Medium guide](https://medium.com/@Jamesroha/a-beginners-guide-to-metahumans-in-unreal-engine-5-6-and-5-7-e9b14fadbf3d)

### Inferences
- The legal direction is favourable: a non-Unreal mobile app may ship MetaHuman characters, with cost only for companies above USD 1 million annual gross revenue (seat licences for the people who work with the tools, by the common reading).
- The unresolved point for this use case is scope: every verified sentence speaks of "MetaHuman characters and animation". An app that ships only the hair, fitted to its own head mesh, is not obviously the same thing as shipping a MetaHuman character. This needs the EULA definitions or a written answer from Epic.
- Technically, MetaHuman hair is authored as strand grooms with card and mesh LODs intended for Unreal's groom system; taking the card/mesh LODs into another renderer means re-exporting geometry and textures and rebuilding the hair shader. This is general knowledge, not verified from a page in this research.
- With the October 2026 EULA update the earlier "no AI training" clause appears to be gone, so it would no longer block, for example, training a hairstyle classifier on renders; confirm against the live EULA first.

### Gaps
- The Unreal Engine EULA text itself (definitions, Section 6(e), rules on distributing content to end users, standalone redistribution): could not be verified — unrealengine.com returned HTTP 403 / a bot check on every attempt.
- Whether hair grooms and their card/mesh LODs used separately from a MetaHuman body are covered by the cross-engine permission: could not be verified.
- Whether MetaHuman hair downloaded through Fab/Quixel Bridge under older terms is UE-Only: only a secondary source; could not be verified.
- Number and variety of MetaHuman preset hairstyles and their card-LOD polygon counts: not found in any source read.

## 3. Blender Studio assets / Human Base Meshes bundle / Blender hair assets

### Takeaway
The Human Base Meshes bundle is CC0 but is a set of sculpting base meshes; no CC0 library of ready hairstyles from Blender was found. Blender's own pages could not be opened directly, so this rests on search excerpts.

### Cited Findings
- Human Base Meshes bundle: current listing v1.4.1, credited to Blender Studio and community contributors, about 49 MB, needs Blender 4.2 LTS or newer, licence CC0 (via search snippet) — [Blender demo files page](https://www.blender.org/download/demo-files/)
- The bundle's models are base meshes for sculpting humanoid figures, ready for the Multiresolution modifier — [Blender wiki, Human Base Meshes bundle](https://wiki.blender.org/features/asset_system/asset_bundles/human_base_meshes/)
- The demo page has a Hair section pointing to the geometry-nodes hair system introduced in Blender 3.3 LTS, and lists a "Hair Comb" asset by Andy Goralczyk with no licence shown; no CC0 hair-curves bundle was listed (via search snippet) — [Blender demo files page](https://www.blender.org/download/demo-files/)

### Inferences
- Blender is useful here as a tool (converting, fitting, baking hair), not as a source of a hairstyle library.

### Gaps
- Contents of the Blender Studio asset-bundles repository and any hair in it: could not be verified (HTTP 403).
- Licence of the procedural hair node assets bundled with Blender since 3.5: could not be verified.
- Licences of hair on Blender Studio film characters: not checked.

## 4. Ready Player Me: status and asset licence

### Takeaway
Ready Player Me is gone as a source: Netflix announced the acquisition on 19 December 2025 and the service, including the PlayerZero avatar creator and developer APIs, was wound down on 31 January 2026. No open-source or permissive release of its hair or avatar assets was found.

### Cited Findings
- Netflix announced the acquisition on 2025-12-19; terms undisclosed; the service winds down on 2026-01-31 including the online avatar creation tool PlayerZero — [TechCrunch, 2025-12-19](https://techcrunch.com/2025/12/19/netflix-acquires-gaming-avatar-maker-ready-player-me/)
- The article says nothing about what happens to existing avatars, the SDK or developer assets, and nothing about open-sourcing — [TechCrunch, 2025-12-19](https://techcrunch.com/2025/12/19/netflix-acquires-gaming-avatar-maker-ready-player-me/)
- After shutdown the API and SDKs stopped functioning; already exported GLB files still work, avatars served from the company's servers do not (competitor blogs, promotional) — [Genies blog](https://genies.com/blog/ready-player-me-shutdown); [Avatar SDK blog, 2026-08-31](https://avatarsdk.com/blog/2026/08/31/avatar-platforms-2026-whos-alive-whos-gone/)

### Inferences
- Any hair taken from previously exported Ready Player Me avatars would have no current licensor to confirm terms with; it should not be used as a library.

### Gaps
- The licence under which previously exported avatars may still be used commercially: could not be verified (the original terms pages were not retrieved).

## 5. Commercial stores: Reallusion Character Creator, Daz 3D, VRoid, Unity Asset Store, Fab

### Takeaway
Fab and the Unity Asset Store both allow shipping purchased hair inside a compiled commercial app on any engine, with no per-seat fee for art assets, as long as the assets are not distributed standalone; Unity's terms forbid AI training with the assets and Fab sellers may tag assets "NoAI". Reallusion requires a negotiated Enterprise licence for exactly this use case (in-app character customisation), and Daz requires a per-product Interactive Licence that not every product offers.

### Cited Findings
Fab (Epic):
- Standard Licence summary (primary, fetched; the summary states the full EULA is the binding text): "Use the assets commercially or privately"; "Commercially distribute your Projects with the Fab assets incorporated into it"; "Use the assets with any compatible tools (usage is not limited to Unreal Engine)"; not allowed: "Resell or redistribute the asset for free on a standalone basis or allow others to do the same"; "Both pricing tiers (Personal and Professional) grant you the same scope of rights." — [Fab EULA / Standard Licence summary](https://www.fab.com/eula)
- Tiers: Personal is for buyers who "have not generated more than $100,000 USD in gross revenue from commercial activity in the last 12 months"; Professional above that. Assets may alternatively be offered under CC-BY. The NoAI tag "indicates that an asset must not be used for generative AI data collection" and cannot be combined with CC-BY — [Fab documentation, licences and pricing](https://dev.epicgames.com/documentation/en-us/fab/licenses-and-pricing-in-fab)

Unity Asset Store (EULA last updated 2024-12-04; primary, fetched):
- Grant: "to incorporate the Asset, together with substantial, original content not obtained through the Unity Asset Store, into an electronic application or digital media that has a purpose, features, and functions beyond" the asset, and distribute it "as incorporated and embedded in that Licensed Product" — [Unity Asset Store terms](https://unity.com/legal/as-terms)
- Art assets may be used "on an unlimited number of computers provided that these computers belong to END-USER"; only Extension Assets (tools) are per seat — [Unity Asset Store terms](https://unity.com/legal/as-terms)
- No clause requiring use in the Unity engine was found; the nearest wording is "END-USER may use the licensed Assets only for their intended purpose" — [Unity Asset Store terms](https://unity.com/legal/as-terms)
- Prohibited: to "use the Unity Asset Store or Assets for purposes such as training an artificial intelligence or machine learning model" or "as inputs for artificial intelligence or machine learning model programs"; also to "enable a customer or user of a Licensed Product to sell, transfer, distribute, lease, or lend the Assets for commercial gain" — [Unity Asset Store terms](https://unity.com/legal/as-terms)

Reallusion (Content EULA last updated 2026-11-01; primary, fetched):
- Standard Licence allows "commercial games, AR/VR projects, interactive software, and standalone applications" when the content is "fully integrated, compiled, or packaged into the final application" — [Reallusion Content EULA](https://www.reallusion.com/Content/EULA/EULA.htm)
- Enterprise Licence is required for "In-game or in-app character creation/generation using Reallusion Content (Section 1.16)"; hair (ccHair) is listed among CC Components — [Reallusion Content EULA](https://www.reallusion.com/Content/EULA/EULA.htm)
- Standard Licence excludes use "For machine learning, artificial intelligence (AI) training, fine-tuning, or model validation" — [Reallusion Content EULA](https://www.reallusion.com/Content/EULA/EULA.htm)
- Unlocking pre-made cosmetics through in-app purchases is allowed provided "the underlying Content cannot be separately extracted into standalone 3D file formats" — [Reallusion Content EULA](https://www.reallusion.com/Content/EULA/EULA.htm)
- Older forum posts describe an "Extended License" for store hair in games; the current EULA text read here no longer mentions it — [Reallusion forum](https://forum.reallusion.com/PrintTopic526096.aspx); superseded by [Reallusion Content EULA](https://www.reallusion.com/Content/EULA/EULA.htm)

Daz 3D:
- "An Interactive License is required when using or distributing 3D content from the Daz 3D store" in video games or other applications; not every product offers one because "the creator of each product chooses whether or not to offer an Interactive License" — [Daz Interactive Licence info](https://www.daz3d.com/interactive-license-info)
- Forum posts (not licence text) describe it as a one-time purchase per product, not per unit sold, at around USD 50 for some items — [Daz forum](https://www.daz3d.com/forums/discussion/comment/9056431)

VRoid (anime style):
- Guidelines, via search snippet (page returned HTTP 403): any individual or corporation may sell or use commercially meshes, textures and preset items provided by VRoid Studio unless a special clause is indicated — [VRoid Studio guidelines](https://vroid.com/en/studio/guidelines)

### Inferences
- A paid hair-card pack bought on Fab or the Unity Asset Store is the lowest-friction route to realistic, phone-ready hairstyles: one-time cost per pack, any engine, no revenue share. The condition to engineer for is that the hair files cannot be pulled out of the app as standalone assets, and per-listing terms (NoAI tag, any "UE-only" marking on Epic-published items) must be read for each purchase.
- Unity's AI clause means store hair must not be used to train a hairstyle classifier (for example by rendering it for training data).
- Reallusion and Daz are poor fits: the product is by definition an in-app character customisation system, which Reallusion gates behind Enterprise terms, and Daz licensing is piecemeal per product.
- VRoid hair is anime-styled and procedurally authored, so it does not suit a photo-realistic avatar regardless of licence.

### Gaps
- The full Fab EULA body (UE-Only Content definition, extraction rules, last-updated date): only the summary was retrievable.
- Which Fab hair listings are marked UE-only or NoAI: not surveyed.
- Daz EULA Section 3.0 wording and current Interactive Licence prices: not retrieved.
- VRoid Studio Terms of Use Articles 5 and 11 (redistribution of preset data as-is): could not be verified.
- Typical polygon counts and prices of specific marketplace hair-card packs: only anecdotal listings seen (roughly USD 12–130 per pack on ArtStation/CGTrader).

## 6. Free libraries: Sketchfab, Poly Haven, Quaternius, Kenney, OpenGameArt, Microsoft Rocketbox

### Takeaway
No CC0 or CC-BY pack of realistic hairstyles was found on these sites. Quaternius offers 20 stylised hairstyles but moved its site licence from CC0 to its own "Quaternius Asset License v1.0" on 28 August 2026 (still fine for shipping inside an app, no standalone redistribution); Microsoft Rocketbox is 115 MIT-licensed avatars whose hair may not be separable.

### Cited Findings
- Quaternius "Universal Base Characters": 20 mix-and-match hairstyles across six base characters; formats FBX, OBJ, Blend, glTF; average 13k triangles (stated for the kit); the pack page still says "Free to use in personal, educational and commercial projects" (CC0 License) — [Quaternius pack page](https://quaternius.com/packs/universalbasecharacters.html)
- Quaternius licence page now shows the "Quaternius Asset License (QAL) v1.0", last updated 8/28/2026, not CC0: you may not "Resell or redistribute the Assets themselves" nor "extract, repackage, sublicense, sell, or otherwise redistribute the Assets" standalone; distributing a completed product that incorporates them is permitted; changes "will not apply retroactively to Assets you've already obtained under an earlier version"; AI training is not mentioned — [Quaternius licence page](https://quaternius.com/license.html)
- Microsoft Rocketbox: "The library of avatars is now released under MIT License."; 115 rigged avatars; FBX with textures; four poly levels (hipoly, midpoly, lowpoly, ultralowpoly); repository archived/read-only; the page does not say whether hair is a separate mesh — [Microsoft Rocketbox repository](https://github.com/microsoft/Microsoft-Rocketbox)
- OpenGameArt: at least one CC0 hair model ("toon dread ponytail" by tiko479) is in circulation, as cited in a third-party CC0 notice — [third-party hair library LICENSE.txt](https://app.cinevva.com/blog/hair/library/LICENSE.txt)
- A general search for free game-ready realistic hair returned marketplace listings (CGTrader "Royalty Free No Ai License", ArtStation, Superhive) rather than CC0/CC-BY packs — [example CGTrader listing](https://cgtrader.com/free-3d-models/character/woman/free-red-hair-woman-game-ready-d01822c9-61e5-4a84-8d7f-5f9a4920b700)

### Inferences
- Quaternius hair is low-poly and stylised: suitable for 60 fps but not for a realistic avatar. A copy downloaded before 28 August 2026 remains CC0 by the licence's own non-retroactivity clause, but proof of download date would be needed.
- Rocketbox could give realistic low-poly hair shapes under MIT if hair can be cut from the head meshes; that needs inspection of the files.

### Gaps
- Poly Haven and Kenney: no hair assets surfaced; absence not confirmed on the sites themselves.
- Sketchfab: individual CC0/CC-BY hair models exist per uploader but no curated pack was found; provenance of individual uploads is hard to trust and was not surveyed.

## 7. Academic hairstyle datasets: are any commercially usable?

### Takeaway
None of the academic strand datasets whose licence could be read is usable in a commercial product: Hair20k, DiffLocks, CT2Hair and HiSa/HiDa are all non-commercial, and DiffLocks is the only one with a stated paid route (commercial licensing through Meshcapade). USC-HairSalon's own licence could not be found.

### Cited Findings
- Hair20k: 21,054 hairstyles (10,527 models in the download, mirrored by script), created by augmenting the 343 USC-HairSalon models; strand polylines, about 10,000 strands per model, USC-HairSalon .data format; 10 categories. Licence: "The license granted is for internal, non-commercial research, evaluation or testing purposes only."; "You are not allowed to sublicense or distribute the DATA in whole or in part to any third party." — [Hair20k project page](https://zhouyisjtu.github.io/project_hair/hair20k.html)
- USC-HairSalon (343 hairstyles): the Hair20k page states no licence for it and only links to the original project — [Hair20k project page](https://zhouyisjtu.github.io/project_hair/hair20k.html)
- DiffLocks (40K synthetic hairstyles, registration required): licence grants use for the sole purpose of non-commercial scientific research, non-commercial education or non-commercial artistic projects; prohibits incorporation in a commercial product and training of methods/networks for commercial use; commercial licensing is offered through Meshcapade (sales@meshcapade.com) — [DiffLocks licence](https://difflocks.is.tue.mpg.de/license.html)
- CT2Hair (Meta): repository licence "Creative Commons Attribution-NonCommercial (CC BY-NC) 4.0"; "We have 10 samples with different hairstyles"; CT density volumes (7.2 GB) plus 10 strand models (248 MB) — [CT2Hair repository](https://github.com/facebookresearch/CT2Hair)
- Perm (Adobe): code under the MIT licence; no licence stated for weights or data; the data offered is Hair20k and processed USC-HairSalon plus fitted parameters for all 343 styles; models trained on Adobe internal data need an "individual release license" — [Perm repository](https://github.com/c-he/perm)
- HiSa & HiDa (HairStep): "available for non-commercial research purposes only"; 1,250 real images with 2D annotations (masks, strokes, strand maps, depth), not 3D hair models — [HairStep repository](https://github.com/GAP-LAB-CUHK-SZ/HairStep)
- Cem Yuksel's hair model files: "You may freely download and use the hair model files provided above for your personal or research projects." — [Cem Yuksel hair models](https://cemyuksel.com/research/hairmodels/)

### Inferences
- Hair20k inherits from USC-HairSalon, so anything derived from either should be treated as research-only.
- These datasets are strand curves (roughly 10,000 strands per head), which are not directly renderable at 60 fps on a phone anyway; they would need conversion to cards.
- A method whose code is MIT (Perm) is still not commercially clean if its weights were trained on research-only data.

### Gaps
- USC-HairSalon licence: could not be verified (no terms found on any page read).
- NeRSemble, GroomGen data, Hair3D: could not be verified (searches returned nothing relevant).
- Price and terms of a Meshcapade commercial licence for DiffLocks: not public.
- One paper lists CT2Hair as CC BY-NC-ND rather than CC BY-NC; the repository says CC BY-NC 4.0. Non-commercial either way.

## 8. What shipping avatar products do for hair; open-source "hairstyle retrieval from a photo"

### Takeaway
The only product whose documentation describes its hair pipeline is Avatar SDK (MetaPerson): it offers a "predicted" haircut chosen for the photo, a per-avatar "generated" haircut, a predefined hairstyle set, and runtime recolouring with automatically detected colour. The closest openly published building block for picking a hairstyle from a photo is Microsoft's Hairmony (a hairstyle taxonomy and labelled data), whose licence could not be confirmed.

### Cited Findings
- Avatar SDK: "there is a generated haircut for each avatar. This haircut is unique and generated for each particular avatar based on the source image" (via search snippet) — [Avatar SDK FAQ](https://avatarsdk.com/faq/)
- Avatar SDK Web API lists "predicted" head/haircut/bust variants, and a release note says the predicted haircut is used instead of the generated one for long hair (via search snippet) — [Avatar SDK Web API docs](https://api.avatarsdk.com/doc/head_20/); [MetaPerson release notes](https://docs.metaperson.avatarsdk.com/business-integration/release_notes/desktop)
- Avatar SDK Unity plugin recolours the haircut texture at runtime, with basic properties detected automatically (via search snippet) — [Avatar SDK recolouring docs](https://docs.avatarsdk.com/unity-plugin/3.0.1/how_to_recolor_textures.html)
- Avaturn lets users recolour hair; hairstyles with visible scalp (bald, mohawk) need a special "haircap" (via search snippet) — [Avaturn hair asset docs](https://docs.avaturn.me/docs/ux_customization/assets/hair/)
- Market status per a competitor's blog (promotional, unverified): Union Avatars offline since July 2026; Avaturn and in3D belong to the same company; Avaturn and MetaPerson Pro plans both USD 800/month for 1,000 avatars; Genies released its avatar SDK free on the Unity Asset Store in 2026, Unity-only — [Avatar SDK blog, 2026-08-31](https://avatarsdk.com/blog/2026/08/31/avatar-platforms-2026-whos-alive-whos-gone/)
- Hairmony (Microsoft, SIGGRAPH Asia 2024): hairstyle taxonomy of 18 attributes (10 global, 8 local over 8 scalp regions; 74 labels per hairstyle); a synthetic library expanded to 480 distinct 3D strand hairstyles; classifier trained on 100,000 synthetic 512×512 renders; evaluated on a labelled FairFace subset — [Hairmony paper](https://arxiv.org/html/2410.11528v1)
- The Hairmony repository releases the taxonomy definition, synthetic training images with CSV labels, and labels for a FairFace subset; it does not mention a trained model or the 3D hairstyles themselves, and the licence text was not shown on the page — [Hairmony repository](https://github.com/microsoft/hairmony)

### Inferences
- The industry pattern matches the intended design: classify or retrieve the nearest library hairstyle from the photo, fit it to the head, recolour from the photo; a per-user generated hair mesh is an extra on top.
- Hairmony shows the retrieval step can be trained purely on renders of one's own hair library, labelled by attributes. That is reproducible with a CC0 library, avoiding both the research-only datasets and the store AI-training clauses.

### Gaps
- Apple Memoji, Meta Avatars, Snap Bitmoji, Zepeto, Didimo, Spatial, in3D: no published description of hair selection from a photo was found.
- Size of the hairstyle libraries of Avatar SDK and Avaturn: not stated in the pages seen.
- Hairmony licence (code, taxonomy, data): could not be verified.
- No permissively licensed, ready-to-use "photo to nearest library hairstyle" implementation was found.

## 9. Which library or combination fits "choose the closest hairstyle, fit it to the head, colour it from the photo"?

### Takeaway
The only source verified from primary pages as free of licence trouble is the MakeHuman CC0 set (35 hairstyles; more with attribution via the CC-BY packs); for realistic quality the practical complement is a small number of purchased hair-card packs from Fab or the Unity Asset Store, which may be shipped inside a compiled app on any engine. MetaHuman hair is promising but should wait for the EULA text or Epic's written confirmation.

### Cited Findings
- MakeHuman core/CC0 assets: no payment, no notices, no attribution — [MakeHuman licence page](https://static.makehumancommunity.org/about/license.html)
- Fab Standard Licence: commercial distribution of projects with assets incorporated, any compatible tool, no standalone redistribution — [Fab EULA / Standard Licence summary](https://www.fab.com/eula)
- Unity Asset Store: assets may ship embedded in an application; AI/ML training with them is prohibited — [Unity Asset Store terms](https://unity.com/legal/as-terms)
- MetaHuman: cross-engine use stated in Epic's FAQ (via search snippet), seat licence above USD 1 million revenue — [metahuman.com/license](https://www.metahuman.com/license)
- Academic datasets read are non-commercial — [Hair20k](https://zhouyisjtu.github.io/project_hair/hair20k.html); [DiffLocks licence](https://difflocks.is.tue.mpg.de/license.html); [CT2Hair](https://github.com/facebookresearch/CT2Hair)

### Inferences
- Ranking by licence safety for this use case: (1) MakeHuman CC0 packs; (2) MakeHuman CC-BY packs with a credits screen; (3) purchased Fab / Unity Asset Store hair-card packs, protected against extraction and checked per listing; (4) MetaHuman hair, pending confirmation; (5) Quaternius (stylised only); not usable: Reallusion without Enterprise terms, Daz without per-item Interactive Licences, Ready Player Me, all academic strand datasets.
- A classifier for the retrieval step should be trained only on renders of CC0 or self-made hair, since Unity's terms and Fab's NoAI tag restrict AI use of store assets.
- Coverage gap to plan for: the CC0 set is weak on men's short cuts and on curly/coily textures; those are the styles most worth buying or commissioning.

### Gaps
- No library was measured for polygon count or 60 fps suitability in this research; all phone-performance statements are expectations from the asset type (cards/alpha meshes), not measurements.
- Epic's EULA text and the Fab EULA body remain unread; both are needed before relying on MetaHuman or Epic-published Fab hair.
