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
| Çekimden avatara, telefonda | çalışıyor (yaklaşık 4,1 sn; 4 Aralık'tan beri normal modeli olmadan, uygulama 196 MB) | çalışıyor (7 Aralık'ta bugünkü kodla 17,4–18,5 sn; 3 Aralık'ta 15,2 sn; normal modeli işlemcide) | Python başvurusu |
| Yönlendirmeli otomatik çekim | çalışıyor, telefonda denendi | çalışıyor; 7 Aralık'ta telefonda gerçek yüzle denendi: üç fotoğraf kendiliğinden çekildi (yan çekimler 32° ve 33° dönüşte), avatar 17,4 sn'de oluştu. Yan çekim sınırı kayıtlı fotoğraflarla 28°'den 24°'ye indirilmişti; kişi daha çok döndüğü için sınırın kendisi sınanmadı | – |
| Avatar kitaplığı ve dört ekranlık akış | çalışıyor, telefonda denendi | dört ekran da 7 Aralık'ta telefonda görüldü (çekim ekranı gerçek yüzle); aynı gün bulunan, avatarlı bir ekrandan geri dönünce uygulamanın donması düzeltildi | – |
| Sesle konuşma | çalışıyor (8 sn'lik klip 0,1 sn'de hazır) | çalışıyor, 7 Aralık'ta telefonda sessiz oynatmayla görüldü (ses kulakla dinlenmedi). Aynı gün bulundu: kareler ekrana yaklaşık 0,65 sn geç çıkıyordu (dudaklar sesin gerisinde); düzeltildi, gecikme 29 ms | aynı kod, komut satırından |
| Canlı ayna | çalışıyor, telefonda denendi (ARKit); 7 Aralık: kaşlar ARKit'in kastettiği kadar hareket ediyor; ARKit bu telefonda iki kaşı ayırmadığı için hangi kaşın kalktığı artık kamera görüntüsünden ölçülüyor (kayıt üzerinde ölçüldü, sınandı ve canlı yüzle denendi: tek kaş ayrı kalkıyor) | çalışıyor (MediaPipe); 7 Aralık'ta telefonda gerçek yüzle denendi: saniyede 30 ölçüm, kamera açıkken ortalama 38,5 kare/sn çizim (en düşük 34), göz kırpınca avatarın gözü kapanıyor, baş dönüşü doğru yönde. İlk denemede 12 ölçüm ve 13 kare/sn idi. Yanak şişirme hiç, dudak büzme zayıf geliyor. Son iki düzeltme (ekrana gecikme; kapak kazancının dinlenmeye bağlanması) beşinci kamera denemesinde doğrulandı: 38,8 kare/sn (en düşük 36), kareler istekten 62 ms sonra ekranda, tek göz kırpınca o göz tam kapanıyor (açık kalan göz avatarda biraz fazla kısılıyor) | – |
| Parça parça gelen sesle konuşma (akış) | çalışıyor, telefonda denendi: kareler toplu işlemeyle birebir aynı, ilk ses 0,26 sn'de; kaynak gerçek ağ değil | çalışıyor (7 Aralık), telefonda sessiz denendi: ilk ses 0,25 sn'de, gönderim durunca bekleyip sürdürüyor | aynı kod, komut satırından |
| Konuşmayı video dosyası yapma | çalışıyor, telefonda denendi (8,3 sn'lik klip 1080×1920, sesli, 5,5 sn'de); dosya ayrıca sayısal olarak doğrulandı | çalışıyor (7 Aralık): aynı klip 1080×1920, sesli, 24,6 sn'de; dosya sayısal olarak doğrulandı, ses ile dudak 0,02 ms içinde çakışıyor; paylaşma düğmeleri denenmedi | `speak.py` |
| Gözler kişinin fotoğrafından (iris resmi, göz akı rengi, iris boyu) | çalışıyor (5 Aralık), telefonda üretildi ve çizimi doğrulandı | aynı ortak kod; 7 Aralık'ta telefonda avatar üretildi, irisler ekran görüntüsünde görüldü | aynı kod; C++ ile Python birebir aynı |
| Kirpikler ve üst kapak gölgesi (şablonun kendi kartları ve kabuğu, her avatarın kapağına bağlanır) | çalışıyor (7 Aralık): Mac'te beş avatarda ve telefonda kamerasız çizimde bakıldı, 63–69 fps; eski avatarlar da alıyor; kullanıcı telefonda baktı: iyi görünüyor | aynı ortak kod; 7 Aralık'ta telefonda çizildi, 60 sn'de ortalama 36,5 fps (en düşük 33); blendshape'ler işlemciye alındıktan sonra yaklaşık 84 | aynı kod |
| Çizim hızı, 3 dakika ekranda | ortalama 59,6 fps (3 Aralık; 7 Aralık'taki çizici değişikliğinden sonra yeniden ölçüldü: yine 59,6, en düşük saniye 52) | 3 Aralık: ortalama 43 fps; 7 Aralık (kirpiklerle, blendshape'ler işlemcide, sırada en çok bir kare): ortalama 83,9 fps, 30'un altında saniye yok (en düşük saniye 50, ilk 30 saniyede; sonra 82–84), kareler istekten 24–31 ms sonra ekranda | – |

Galaxy A56'da 7 Aralık'ta önce kamera açılmadan denendi (kayıtlı çekimlerden avatar, konuşma, akış,
video ve filtreler, sessiz); sonra kullanıcının onayıyla kamera beş kez açılıp çekim kılavuzu ve
canlı ayna gerçek yüzle denendi. Bu denemelerden dört düzeltme çıktı: aynaya hafif bir kamera oturumu
(saniyede 12 yerine 30 ölçüm), blendshape'lerin işlemcide uygulanması (çizim yaklaşık iki kat hızlı;
ortak kod olduğu için iPhone'da da geçerli; iPhone 13'te kamerasız denendi, görüntü ve hız değişmedi), MediaPipe'ın göz kapağı değerine
kazanç, ve ekrana 0,65 sn geç çıkan karelerin 29 ms'ye indirilmesi. Ayrıntı:
`avatar-prototype/README.md`, "Android'i iPhone ile eşitleme" ve "Android'de kamerayla denemeler".

### Ölçülen doğruluk

20 kişinin gerçek stüdyo fotoğraflarında (FaceScape; derinlik benzetimle üretildi), oturan
yüzün taramaya ortalama uzaklığı:

| Yöntem | Uzaklık |
|---|---|
| Ortalama şablon (oturtma yok) | 1,83 mm |
| Yüz noktaları + normaller (iki telefonun ortak tabanı) | 0,97 mm |
| + derinlik + yüzey düzeltmesi (TrueDepth'li iPhone) | 0,35 mm |

Milimetreler 63 mm göz bebeği aralığı varsayımına dayanır. Kendi çekimlerimizde (sekiz kişi,
iPhone 13, 7 Aralık) tarama yok; orada yüz, oturtmanın görmediği bir derinlik haritasından ortalama
1,80 mm uzakta (kişiler arasında 1,18–2,28; üç haritadan yalnızca ikisi kullanıldığı için zor bir
ölçü, yukarıdaki sayılarla karşılaştırılmaz). Ayrıntılar ve sınırlar: [ADR-001](docs/adr/0001-gercek-kisiden-avatar-yontemi.md).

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
- Kendi çekimlerimizle doğrulama sekiz kişiyle yapıldı (iPhone 13; `avatar-prototype/README.md`,
  "Sekiz kişiyle iPhone çekimleri"). Şekil ve rig sekizinde de düzeltme gerektirmedi (göz kırpma
  gözü kapatıyor, dinlenen ağız kapalı). Yüzüne saç düşen iki kişide saç cilt dokusuna geçmişti
  (8'de 6); aynı gün dokuma düzeltildi (bölütleyicinin saç sınıfıyla yalnızca başın saçı dışarıda
  tutuluyor; sakal, bıyık ve kaş korunuyor): saç izleri gitti, bir kişide alında tek bir ince tel kaldı
  (8'de 7, biri sınırda). İş planındaki "10 kişiden 8'i elle düzeltme gerektirmesin" ölçütüne göre
  bu değerlendirme çizimlere bakılarak yapıldı ve Claude'a ait; kullanıcı henüz karar vermedi.
  Düzeltme Galaxy A56'da ve iPhone 13'te kayıtlı çekimlerle çalıştırıldı (iPhone'un dokusu Mac'inkiyle
  aynı; doku adımı 2,3 sn'den 2,4–2,5 sn'ye çıktı). Android'le çekilmiş çok kişili veri yok.
- Doku çekim ışığını taşıyor: bir yanı sıcak, öbür yanı soğuk ışık alan yüz her sahnede öyle
  görünür (sekiz kişinin beşinde belirgin).
- Baş dönükken açık ağzın köşesinde yan dişler parlak, buruşuk bir leke gibi görünüyor (rig ve
  çiziciye ait, sekiz kişide de).
- Android'de yüz, derinlik sensörü olmadığı için iPhone'dakinden daha az ayrıntılı
  (0,97 mm'ye karşı 0,35 mm) ve avatar üretimi daha yavaş.
- Canlı aynada baş yalnızca sağa–sola döner; şablonda dil şekli yok.
- Parça parça gelen (akış) sesin kaynağı şimdilik parçalara bölünmüş bir klip, gerçek bir ses
  servisi değil. Akış ve video çıktısı iki telefonda da var; Android'de video daha yavaş hazırlanır
  (aynı klip için 5,5 sn'ye karşı 24,6 sn).
- Galaxy A56'da kamera açıkken ekran kartı aynı işi 3,4 kat yavaş bitiriyor (uygulamadan
  değiştirilemedi): ayna ortalama 38,5–38,8 kare/sn çiziyor, kamerasız yaklaşık 84.
- Android'de canlı aynayı ölçen MediaPipe yanak şişirmeyi hiç, dudak büzmeyi ve ağzın yana kaymasını
  zayıf veriyor; göz kapağı için kazanç eklendi, bunlar için eklenmedi.
- Blendshape'lerin işlemcide uygulanması iPhone 13'te denendi (hız ve görüntü aynı; canlı aynada
  kamera açıkken de 59,8 kare/sn). Android'de ses kulakla dinlenmedi, paylaşma düğmelerine
  basılmadı; aynada tek göz kırpınca açık kalan göz avatarda gerçekte olduğundan fazla kısılabiliyor.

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
