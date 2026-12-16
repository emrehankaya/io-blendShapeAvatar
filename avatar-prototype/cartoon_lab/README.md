# Cartoon atölyesi: oyun kahramanı (15 Aralık 2026)

Uygulamalardan ayrı bir tasarım denemesi. Kişinin avatarından oyun kahramanı tarzında bir karakter kurar ve telefonlardaki
çizim motoruyla (Filament) Mac'te çizer. Ortak çiziciye ve uygulamalara bağlı değildir; görünüş onaylanırsa taşınacak.

```bash
./build.sh                                   # çizici ve malzemeler
../.venv/bin/python portrait.py              # büyük portre        -> out/portre.jpg
../.venv/bin/python poses.py                 # ifadeler, yönler    -> out/ifadeler.jpg, out/hero.jpg
../.venv/bin/python beside.py                # gerçekçi avatarla   -> out/yanyana.jpg
../.venv/bin/python film.py <avatar klasörü> out/a.mp4 [ses.wav ...]        # projenin ses koduyla konuşma
```

- `head.py`: kafa. Taranmış kafa bükülmüyor; temiz ICT şablonuna kişinin **yumuşatılmış, iki yanı eşitlenmiş** farkı ekleniyor
  (burunda biraz fazlası), üstüne kaş kemiği, elmacık, çene ve göz hatları yontuluyor. Topoloji aynı, blendshape'ler çalışıyor.
- `paint.py`: deri, dudak, sakal ve iris, her noktanın kafadaki yerine göre boyanıyor; fotoğraf dokusu kullanılmıyor.
- `hair.py`, `parts.py`, `cloth.py`: saç (tutam tutam), kaş, kirpik hattı, ceket. Hepsi kodla kurulan ağ.
- `character.py`: parçaları birleştirir, ifadeleri uygular (büyüyen gözde kırpma tam kapanacak kadar güçlendirilir).

**Otomatik olan:** kafanın biçimi. **Şimdilik bu kişi için elle ayarlı:** saç kesimi, sakal ve kaş biçimi, ten, saç ve göz
rengi. Başka kişide ve telefonda denenmedi.

## Mac uygulamasında deneme

`bake.py <avatar klasörü>` karakteri `<avatar klasörü>/hero/` içine yazar (ağlar, dokular, ifade farkları; yaklaşık 20 sn).
`hero_renderer.cpp` onu canlı çizer: her ifadede kapak göz küresinden itilir, normaller yeniden hesaplanır, kaş ve kirpik
deriye bağlı kalır, baş döner. Mac uygulamasında "Görünüm > Kahraman"; kendi sahnesi `kahraman.scene` ("Vitrin").
Yalnız Mac'te; telefonlar ve ortak çizici bundan habersiz.
