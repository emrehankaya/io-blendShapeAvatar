# io-blendShapeAvatar

Bir kişinin telefonla çekilmiş üç fotoğrafından (önden ve iki yandan), o kişiye benzeyen,
ARKit tarzı blendshape'lerle hareket eden bir 3B baş avatarı üretir ve bu avatarı sesle ya da
kameradaki yüzle canlı olarak sürer. İşlemin tamamı telefonda yapılır: sunucu yok, ticari
avatar SDK'sı yok.

Bu dal (`prototype`) çalışmanın tamamını taşır; `main` dalında yalnızca deponun ilk README'si vardır.

## Ne yapıyor

1. **Çekim.** Ön kamerayla üç görünüm: ön, bir yan, öbür yan. Ekran, telefonların yüz
   tanıma kaydındaki gibi bir halkayla yönlendirir; poz uygun olup sabit durulunca fotoğraf
   kendiliğinden çekilir.
2. **Oturtma.** Sabit topolojili bir baş şablonu (ICT-FaceKit Light) kişinin yüzüne oturtulur:
   iPhone'da yüz noktaları (MediaPipe) ve TrueDepth derinliği; derinlik sensörü olmayan telefonda
   yüz noktaları ve fotoğraftan tahmin edilen yüzey normalleri (DAViD).
3. **Doku.** Cilt dokusu fotoğraflardan şablonun UV düzenine pişirilir.
4. **Rig.** Blendshape'ler şablonla birlikte gelir; her avatar aynı 55 şekli taşır
   (ARKit'in 52 şeklinden `tongueOut` dışındaki 51'i ve kaş ile yanak için dört ayrık şekil).
5. **Çizim.** Filament ile, üç hazır sahnede (ev, ofis, dış mekân).
6. **Sürme.**
   - **Ses:** bir konuşma klibi → mel spektrogramı → dudak modeli → blendshape ağırlıkları.
   - **Canlı ayna:** ön kamera kişinin yüzünü izler, avatar aynadaki gibi aynısını yapar.
   - **Filtreler:** her blendshape'in yüzdeki yeri ve o anki değeri, avatarın üstünde gösterilebilir.
7. **Video.** Konuşan avatar, sesiyle birlikte telefonda bir `.mp4` dosyasına yazılır.

## Durum (7 Aralık 2026)

| | iPhone 13 | Galaxy A56 | Mac |
|---|---|---|---|
| Çekimden avatara, telefonda | çalışıyor (yaklaşık 4,1 sn; 4 Aralık'tan beri normal modeli olmadan, uygulama 196 MB) | çalışıyor (7 Aralık'ta bugünkü kodla 18,5 sn; 3 Aralık'ta 15,2 sn; normal modeli işlemcide) | Python başvurusu |
| Yönlendirmeli otomatik çekim | çalışıyor, telefonda denendi | yazıldı; 7 Aralık'ta yan çekim sınırı kayıtlı fotoğraflarla ölçülüp 28°'den 24°'ye indirildi; **telefonda yüzle denenmedi** | – |
| Avatar kitaplığı ve dört ekranlık akış | çalışıyor, telefonda denendi | oluşturma ve konuşan avatar ekranları 7 Aralık'ta telefonda görüldü; ana ekran ve çekim ekranı **yalnızca emülatörde** | – |
| Sesle konuşma | çalışıyor (8 sn'lik klip 0,1 sn'de hazır) | çalışıyor, 7 Aralık'ta telefonda sessiz oynatmayla görüldü (ses kulakla dinlenmedi) | aynı kod, komut satırından |
| Canlı ayna | çalışıyor, telefonda denendi (ARKit); 7 Aralık: kaşlar ARKit'in kastettiği kadar hareket ediyor; ARKit bu telefonda iki kaşı ayırmadığı için hangi kaşın kalktığı artık kamera görüntüsünden ölçülüyor (kayıt üzerinde ölçüldü, sınandı ve canlı yüzle denendi: tek kaş ayrı kalkıyor) | 7 Aralık: iPhone'daki dinlenme ölçümü, kaş ve dudak düzeltmeleri, kayıt taşındı; kayıtlı fotoğraflarda ölçüm çalışıyor; **canlı yüzle hiç çalışmadı** (MediaPipe) | – |
| Parça parça gelen sesle konuşma (akış) | çalışıyor, telefonda denendi: kareler toplu işlemeyle birebir aynı, ilk ses 0,26 sn'de; kaynak gerçek ağ değil | çalışıyor (7 Aralık), telefonda sessiz denendi: ilk ses 0,25 sn'de, gönderim durunca bekleyip sürdürüyor | aynı kod, komut satırından |
| Konuşmayı video dosyası yapma | çalışıyor, telefonda denendi (8,3 sn'lik klip 1080×1920, sesli, 5,5 sn'de); dosya ayrıca sayısal olarak doğrulandı | çalışıyor (7 Aralık): aynı klip 1080×1920, sesli, 24,6 sn'de; dosya sayısal olarak doğrulandı, ses ile dudak 0,02 ms içinde çakışıyor; paylaşma düğmeleri denenmedi | `speak.py` |
| Gözler kişinin fotoğrafından (iris resmi, göz akı rengi, iris boyu) | çalışıyor (5 Aralık), telefonda üretildi ve çizimi doğrulandı | aynı ortak kod; 7 Aralık'ta telefonda avatar üretildi, irisler ekran görüntüsünde görüldü | aynı kod; C++ ile Python birebir aynı |
| Kirpikler ve üst kapak gölgesi (şablonun kendi kartları ve kabuğu, her avatarın kapağına bağlanır) | çalışıyor (7 Aralık): Mac'te beş avatarda ve telefonda kamerasız çizimde bakıldı, 63–69 fps; eski avatarlar da alıyor; kullanıcı telefonda baktı: iyi görünüyor | aynı ortak kod; 7 Aralık'ta telefonda çizildi, 60 sn'de ortalama 36,5 fps (en düşük 33) | aynı kod |
| Çizim hızı, 3 dakika ekranda | ortalama 59,6 fps | 3 Aralık: ortalama 43 fps (hafif kademede 60); 7 Aralık, kirpiklerle, 60 sn: 36,5 fps | – |

Galaxy A56'da 7 Aralık'ta yapılan bütün denemeler kamera açılmadan yapıldı: kayıtlı çekimlerden
avatar üretildi, konuşma, akış, video ve filtreler sessiz olarak çalıştırıldı. Çekim kılavuzu ve
canlı ayna bu telefonda gerçek bir yüzle henüz denenmedi. Ayrıntı: `avatar-prototype/README.md`,
"Android'i iPhone ile eşitleme".

### Ölçülen doğruluk

20 kişinin gerçek stüdyo fotoğraflarında (FaceScape; derinlik benzetimle üretildi), oturan
yüzün taramaya ortalama uzaklığı:

| Yöntem | Uzaklık |
|---|---|
| Ortalama şablon (oturtma yok) | 1,83 mm |
| Yüz noktaları + normaller (iki telefonun ortak tabanı) | 0,97 mm |
| + derinlik + yüzey düzeltmesi (TrueDepth'li iPhone) | 0,35 mm |

Milimetreler 63 mm göz bebeği aralığı varsayımına dayanır. Kendi çekimlerimizle ölçüm tek
kişiyle sınırlı. Ayrıntılar ve sınırlar: [ADR-001](docs/adr/0001-gercek-kisiden-avatar-yontemi.md).

## Depo düzeni

| Yol | İçerik |
|---|---|
| [`avatar-prototype/`](avatar-prototype/) | Çalışmanın tamamı; ayrıntılı belge [`avatar-prototype/README.md`](avatar-prototype/README.md) |
| `avatar-prototype/avatarproto/`, `run.py`, `speak.py` | Mac'teki Python başvurusu: oturtma, doku, sahneler, sesle oynatma |
| `avatar-prototype/core/` | Bağımlılıksız C++: oturtma, doku pişirme, avatar dosyaları, ses → ağırlıklar, katmanlı blendshape kontrolü. iOS, Android ve Mac aynı kodu kullanır |
| `avatar-prototype/filament_renderer/` | Ortak çizici |
| `avatar-prototype/ios-capture/` | iPhone uygulaması (SwiftUI, ARKit, MediaPipe, Core ML) |
| `avatar-prototype/android-app/` | Android uygulaması (Kotlin, Camera2, MediaPipe, ONNX Runtime) |
| `avatar-prototype/tools/` | Değerlendirme, karşılaştırma ve dışa aktarma araçları |
| `avatar-prototype/tests/` | Otomatik sınamalar: tek komut, ortak kodu bağımsız bir NumPy uygulamasıyla ve telefonla karşılaştırır |
| `avatar-prototype/config/` | Dudak modelinin ayar dosyası (çıktı → avatar şekli eşlemesi) |
| [`docs/adr/`](docs/adr/) | Karar kayıtları; ADR-001: gerçek kişiden avatar üretim yöntemi (yönetici onayı bekliyor) |
| [`reports/`](reports/), `research_notes/` | Yöntem seçimine temel olan araştırma |
| `BlendShapeAvatarVideo/`, `BlendShapeAvatarVideo.xcodeproj` | Deponun başlangıcındaki eski iOS denemesi; prototip bundan bağımsızdır |

## Başlarken

Her adımın komutları ve gereken dosyalar [`avatar-prototype/README.md`](avatar-prototype/README.md) içinde. Kısaca:

```bash
cd avatar-prototype

# Mac prototipi
uv venv --python 3.12 .venv && uv pip install --python .venv/bin/python -r requirements.txt

# Ortak C++ kodu ve Mac'teki sınama programları
./core/build.sh

# Otomatik sınamalar (derler, denetler; hepsi geçerse çıkış kodu 0)
.venv/bin/python tests/run.py

# iPhone uygulaması (Xcode, xcodegen, CocoaPods)
cd ios-capture && xcodegen generate && LANG=en_US.UTF-8 pod install && open TrueDepthCapture.xcworkspace

# Android uygulaması (Android Studio'nun JDK'sı, NDK 29)
cd ../android-app && ./gradlew :app:assembleDebug
```

### Depoda olmayanlar

Boyutları ya da lisansları nedeniyle depoya girmezler; her birinin nasıl elde edildiği
ayrıntılı belgede yazılı:

- Şablon (ICT-FaceKit) ve ondan üretilen paketler
- Modeller: MediaPipe yüz noktaları ve cilt maskesi, DAViD yüzey normali modeli, dudak modeli
- Filament'in Mac, iOS ve Android paketleri; sahne ışıkları (HDRI)
- Çekim fotoğrafları, üretilen avatarlar ve değerlendirme çıktıları (`out/`)
- Örnek TTS klipleri

## Bilinen sınırlar

- Saç yok; avatar şablonun kel başıyla çizilir.
- Kendi çekimlerimizle doğrulama tek kişiyle yapıldı; iş planındaki "10 kişiden 8'i elle
  düzeltme gerektirmesin" ölçütü sınanmadı.
- Android'de yüz, derinlik sensörü olmadığı için iPhone'dakinden daha az ayrıntılı
  (0,97 mm'ye karşı 0,35 mm) ve avatar üretimi daha yavaş.
- Canlı aynada baş yalnızca sağa–sola döner; şablonda dil şekli yok.
- Parça parça gelen (akış) sesin kaynağı şimdilik parçalara bölünmüş bir klip, gerçek bir ses
  servisi değil. Akış ve video çıktısı iki telefonda da var; Android'de video daha yavaş hazırlanır
  (aynı klip için 5,5 sn'ye karşı 24,6 sn).
- Android'de çekim kılavuzu ve canlı ayna gerçek bir yüzle denenmedi; çizim hızı kirpiklerle
  yalnızca 60 saniye ölçüldü (ortalama 36,5 kare/sn), 3 dakikalık ölçüm yinelenmedi.

## Kullanılan açık kaynak bileşenler

| Bileşen | Lisans | Ne için |
|---|---|---|
| ICT-FaceKit Light | MIT | Baş şablonu ve blendshape'ler |
| MediaPipe | Apache-2.0 | Yüz noktaları, cilt maskesi, Android'de canlı yüz ölçümü |
| DAViD | MIT | Yüzey normali modeli (Android ve Mac; iPhone'da derinlik aynı işi gördüğü için kullanılmıyor) |
| Filament | Apache-2.0 | Çizim |
| ONNX Runtime | MIT | Android'de normal modelini çalıştırma |

Değerlendirmede kullanılan FaceScape verisi yalnızca ticari olmayan araştırma içindir;
verinin kendisi ve ondan üretilen görüntüler bu depoda yer almaz.
