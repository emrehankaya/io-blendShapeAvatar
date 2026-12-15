# Çalışma günlüğü

Her gün yapılan geliştirmeler, kısaca. Ayrıntılar, ölçümler ve denenip bırakılanlar README'deki tarihli
bölümlerde. Yöneticiye giden çalışma raporu (claude.ai belgesi, 7 Aralık 2026) bu günlükten güncellenir.

## 7 Aralık 2026

- Canlı aynada kaşlar: izleyicinin söylediği kadar ve iki kaş ayrı ayrı kalkıyor; dinlenmedeki yerleri çekimden.
- Avatara kirpikler ve göz kapaklarının gölgesi eklendi; ön dişler aydınlatıldı; dinlenen dudaklar kapatıldı.
- Rehberli çekimde yan pozlar daha kolay yakalanıyor.
- Android, iPhone ile eşitlendi: canlı katman, parça parça gelen sesle sürüş, video çıktısı, filtreler.
- Galaxy A56'da kamerayla denemeler. Bulunan dört sorun düzeltildi: blendshape'ler işlemcide uygulanıyor,
  kareler kuyrukta birikmiyor, kapak kazancı ne olursa olsun kapak kapalıda duruyor.
- Ten dokusuna yalnız baştaki saç girmiyor (sakal kalıyor); yüzün dış çizgisi yumuşatıldı.
- Sekiz kişinin (K1–K8) iPhone çekimleriyle avatarlar denetlendi.
- Altı ve beş fotoğraflı çekim denendi; beşte fotoğraflar iki bantta karıştırılıyor ki sakal keskin kalsın.

## 8 Aralık 2026

- Üç fotoğrafa karşı beş fotoğraf yan yana karşılaştırıldı; karar beş.
- Filament ile Unity karşılaştırıldı, iPhone 13'te ve Galaxy A56'da; aynı avatar, sayılar README'de.
- Uygulamanın telefona maliyeti dışarıdan ölçüldü (iPhone'da Instruments, Android'de adb).
  - A56 aynı iş için iki kat işlemci ve bellek harcıyor ve ısınıyor.
  - 60 kare/sn sınırı ısınmayı azaltıyor ama bitirmiyor; Android uygulaması ekrandan 60 kare/sn istiyor.
- İki uygulamada ana ekrandan, var olan çekimin fotoğraflarıyla avatarı yeniden yapma eklendi.
- Videonun önizlemesi telefon sessizdeyken de sesli oynuyor.

## 9 Aralık 2026

- Platforma özel yazım denendi; ortak C++ kodunda kalındı, denemeden kazanılanlar alındı.
- Her pozda üç fotoğraf çekilip en iyi puanlı olan tutuluyor.
- Android'de de beş görünüm denendi.
  - İki telefonda gerçek seri çekimler yapıldı; beşe karşı üç karşılaştırıldı.
  - A56'da beş fotoğraflı dokunun bir yanının mavileşmesinin ve çene altındaki çizginin nedeni yazıldı.
  - İki telefonda da üç görünüme dönüldü.
  - Yan görünümler hedef bir açıya yönlendiriliyor; açı çekim ekranında gösteriliyor.
- Fotoğrafların yalnız parlaklığı eşitleniyor (rengi değil); doku çeneyle aynı hizada değil, çene çizgisinin
  altında bitiyor.
- Göz ve ağız açıklığı yüzün orta çizgisine göre ölçülüyor; Android aynasında dudak yuvarlaması yüz
  noktalarından ölçülüyor.
- Kişinin kendi saçı, başın üstünde bir kabuk ve sarkan yerde bir perde olarak denendi (yalnız Mac).

## 10 Aralık 2026

- Saç ortak çekirdekte yapılıyor ve iki telefonda ortak çiziciyle çiziliyor; ten dokusu kulaklara kadar
  taşındı.
- Kullanıcı saç kabuğunu çok kötü buldu (gerçekçi değil, fotoğraftakine benzemiyor).
  - Katmanlı teller denendi, geri alındı.
  - Saç için başın etrafında çekilen videodan Object Capture ile 3B model denendi (Mac).
- Tek videodan avatar denendi (Mac): avatarı yine ortak kod yapıyor, kaynağı videodan çıkan 3B model.
- Mac uygulaması "Avatar Stüdyo": telefonların ortak kodunun hızlı önizlemesi.

## 11 Aralık 2026

- Baş boynun üstünde dönüyor (`setHeadPose`); omuzlar yerinde, dönüş baş ve boyun eklemlerine paylaşılıyor.
- Kulak arkasındaki açık renkli halka giderildi.
- Baygın gözler düzeltildi.
- Kaşlar iki yanda eşit kalkıyor.
  - Konuşmada: kaş eşlemeleri simetrik; önce sağ kaş solun yarısı kadardı.
  - Mac canlı kipte: kaş yükseklikleri yüz noktalarından ölçülüyor.
- Boyundaki kırışıklar yumuşatıldı (`smooth_neck`); çene altında dokunun bitişindeki diş soldurularak giderildi.
- Boğazın altı videodan geliyor.
  - Çene altı ve boğaz taramaya oturtuluyor (`fit_under_chin`, ortanca 0,9 mm).
  - Sakal taramanın dokusundan boyanıyor (`neck_colour`).
  - Sakalın parlaklığı yüzdekine eşitleniyor; lamba tonu çıkarılıyor.
- Kullanıcının uygulamada aynı videodan yaptığı avatarda çene altının yanlarında bulanık bir şerit ve boyunda
  açık renkli lekeler görüldü. Düzeltildi:
  - bölge çene ucunun yüksekliğiyle değil, çene çizgisi boyunca sınırlanıyor;
  - doku taramadan yüzey normali boyunca okunuyor;
  - taramadan yalnız sakal alınıyor; çıplak ten avatarın tonunda kalıyor.
- Mac kütüphanesindeki iki avatar (U2 ve IMG_1183) yeni kodla yeniden yapıldı.
- Gün gün çalışma günlüğü (bu dosya) başlatıldı.
- Kullanıcı IMG_1183 videosunda çene altı sakalında silinme gördü (özellikle sol yanda). Tarama ile avatar
  yan yana çizildi; taramanın sakalı temizdi, sorun aktarmadaydı. Düzeltildi:
  - taramanın payı çene çizgisinde tamamlanıyor; çizginin altında ten renginde boş bant kalmıyor;
  - parlaklık eşitlemesi kıllara ve aralarındaki tene aynı oranda uygulanıyor; sakal soluk ve pul pul değil;
  - sakalın boğazdaki alt kenarı diş diş değil, yumuşak bitiyor.
- Cilde ciltaltı saçılması eklendi (Mac, iOS, Android ortak `skin.mat`):
  - ışık gölge sınırının ötesine kırmızı ağırlıklı sarkıyor; burun, dudak ve kulakta daha çok;
  - odanın (HDRI) ışığı da cildin altında yumuşuyor;
  - kulak ve burun kanatları arkadan gelen ışıkta kırmızı parlıyor (kalınlık haritası `thickness.u8`);
  - parlaklık iki loblu (cilt yağı);
  - Mac'te çizim eskisinden yavaş değil.
- Dördüncü sahne "Stüdyo" eklendi (Mac, iOS, Android): oda ışığı kısık, sert ışık sol üst köşeden; gölgeleri görmek için.
  - Bu sahne gölgedeki tırtıklı açık lekeleri gösterdi; giderildi (gölge, saçılan ışığı artık karartmıyor).
  - Gölge haritası avatarın çevresine oturtuldu; gölge kenarlarındaki basamaklar gitti.
- Mac uygulamasına "Işık" kartı eklendi: sahnenin ışığı çalışırken ayarlanıyor.
  - Ana ışığın yönü, yüksekliği, şiddeti, rengi; gölge ve gölge kenarı; oda ışığı.
  - Ayarlar sahne başına saklanıyor; konuşma videosu da bu ışıkla çiziliyor.
  - Ortak çizicide `setLighting`; telefonlar da kullanabilir.
- Değişiklikler dört commit halinde `prototype` dalına gönderildi.

## 14 Aralık 2026

- Gözler artık bakışla dönüyor (Mac, iOS, Android ortak çizici).
  - Ses modeli ve canlı kip `eyeLook` değerlerini zaten veriyordu. Ancak şablonun bu şekilleri yalnız kapağı
    oynatıyordu; göz küresi hep düz bakıyordu.
  - Göz küresi kendi merkezi etrafında dönüyor: ağırlık 1'de yana 30°, yukarı 25°, aşağı 30°.
- Konuşmada modelin sabit bakışı çıkarıldı (`offset` ayarı): sessizlikte yukarı ve sola bakıyordu, artık karşıya
  bakıyor. İki göz birlikte dönüyor; modelin kendi hareketi küçük (±2°).
- Mac uygulamasının "Core ML" konuşma yolu ayar dosyasını okumuyordu (kaş eşitlemesi de oraya hiç gitmemişti).
  - Ağdan sonraki şekillendirme ortak C++ koduna alındı (`avc_speech_shape`); iki yol yalnız ağda ayrılıyor.
  - Mac uygulaması yeniden derlenip açıldı.
- Mac canlı kipinde göz kapatınca avatarın gözü kapanmıyordu.
  - MediaPipe kapalı gözü 0,43–0,70 kırpma ve aşağı bakış olarak okuyor; Mac'te kapak kazancı yoktu.
  - Kapak kazancı eklendi; aşağı bakış indirimi yarıya düştü.
  - Kapak kapandıkça bakış sönüyor (ortak çizici).
  - Kullanıcı canlı kipte denedi: gözler kapanıyor, düzgün çalışıyor.
- Dişler gösterilince avatar alt dişleri göstermiyordu (Mac canlı kip).
  - MediaPipe alt dudağın inişini üst dudağın kalkması olarak okuyor (ARKit'li iPhone kayıtlarıyla karşılaştırıldı).
  - Dudak aralığı yüz noktalarından ölçülüyor; çene kapalıyken eksik kalan aralık alt dudağa veriliyor (ortak kontrol kodu).
- Gülümserken üst dişlerin arasında kırmızı diş eti uçları görünüyordu.
  - MediaPipe üst dudağı ARKit'in yaklaşık iki katı kaldırıyor; Mac canlı kipte üst dudak kazancı 0,6.
  - Diş eti ve ağzın içi artık dişler kadar parlak çizilmiyor (ortak çizici).
- Gülümserken avatarın gözü (çoğu kez sağ göz) kapanıyordu: MediaPipe gülümsemeyi kırpma okuyor; Mac'te kapaktan
  gülümsemenin bir kısmı da düşülüyor.
- Dişler kenetliyken avatarın dişleri ayrılıyordu: MediaPipe diş gösterirken çeneyi biraz açık okuyor.
  - Mac: üst dudak çok kalkmışken küçük çene değeri düşülüyor.
  - Ortak kod: dişler kapalıyken açıklık dudaklarla (önce alt, sonra en çok 0,8'e kadar üst), çene açıkken çeneyle tamamlanıyor.
- Dişler: şablonun diş eti dişleri fazla örtüyordu. Önce dişler uzatıldı, kullanıcı fazla uzun buldu; geri alındı.
  - Artık dişler olduğu gibi, diş eti geri çekiliyor; ne kadar çekileceği kişiden ölçülüyor (`tools/teeth_from_video.py`).
  - Kullanıcının ekran kaydından: üst 10,0 mm, alt 9,7 mm açıkta; Mac kitaplığındaki iki avatara yazıldı.
  - Mac'te videodan avatar yaparken: sondaki diş gösterme saniyeleri ölçülüyor ve 3B modele girmiyor.
  - Dudak dolgusunda alt dudak 1,4'e kadar iniyor; kenetli dişlerde iki sıra da görünüyor, diş eti görünmüyor.
  - Açık: ağız açıkken hiç diş görünmüyor (aşağıda düzeldi); ağız köşesinde gri iç deri (önceden de vardı; 15 Aralık'ta düzeldi).
- Dişler aşırı beyazdı: renk diş hekimliği skalasında B1 ile A1 arası bir fildişi oldu. Çizici sabit renkli
  parçaların rengini şablondan alıyor; eski avatarlar da yeni rengi alıyor.
  - Kullanıcı sonucu iyi buldu.
- Mac uygulaması: yan paneldeki taşma giderildi (ortak kaydırıcı satırı, panel 360 pt). Yeni "Performans" kartı
  uygulamanın, MediaPipe yardımcısının ve arka plan araçlarının bellek ve işlemcisini sistemden okuyor; kare hızı,
  kare süresi ve konuşma klibinin süreleri de görünüyor.
- Mac uygulaması da 60 kare/sn ile sınırlandı (telefonlar gibi). Kaydırıcı sürüklenirken genişleyen panel
  düzeltildi; "Uzaklık" sürüklenirken avatar her adımda yeniden yüklenmiyor.
- Kullanıcı Mac uygulamasının 520–620 MB belleğini fazla buldu. Ortak çizici dokuları, saç ve kirpik dosyalarını,
  oda ışığını ve şekil verisini GPU'ya verdikten sonra da işlemcide tutuyordu; artık yüklemeden sonra bırakıyor.
  - Görüntü bayt bayt aynı; telefonların kullandığı `anchors()` çıktısı da aynı.
  - Mac'te 533 → yaklaşık 490 MB. Kalan büyük pay GPU'da (Retina pencere, 4 kat kenar yumuşatma).
  - Telefonlarda derlendi, ölçülmedi.
- Kullanıcı dişleri canlı kipte hâlâ uzun buldu. Sebep diş eti değil, üst dudak: aralığı tamamlarken 0,8'e kadar
  kalkıyor ve 10 mm'lik dişin tamamını açıyordu. Sınır 0,5'e indi (ortak kontrol kodu).
  - Diş eti çizgisini indirmek dişlerin arasında kırmızı diş eti gösterdi; o yol seçilmedi.
  - Kullanıcı denedi: oldu.
- Burun yana kıvrılınca burun kanadının üstünde koyu bir leke çıkıyordu (Mac canlı kip). Şablonun `mouthLeft`/
  `mouthRight` şekilleri burun deliğinin içini kanattan daha çok oynatıyor; iç yüzey kanadı delip geçiyordu.
  Ortak çizici artık burun deliğinin içini her şekilde dışarıdaki deriyle birlikte oynatıyor. İki avatarda da
  vardı, ikisinde de düzeldi. Önce/sonra videosu çizildi.
  - Kullanıcı denedi: oldu.
- Boyun, omuzlar ve başın arkası, fotoğrafların ulaşmadığı yerler, tek renkti. Artık kişinin alnındaki deriden
  alınan ince doku (gözenekler) ve hafif renk dalgalanması gerçek boyutunda seriliyor (`tools/skin_detail.py`).
  Mac'te avatar yapım akışına eklendi; kitaplıktaki iki avatara uygulandı.
  - İlk denemeler yanaklardan sakal gölgesi, alından kırışık çizgileri taşıdı; doku bu yüzden alının
    istatistiğinden üretiliyor, parçalar kopyalanmıyor.
  - Telefonlarda (ortak C++ pişirme) boyun o sırada hâlâ tek tondu (aşağıda taşındı).
  - Kullanıcı ilk sürümü öncekinden iyi ama lekeli buldu. Doku alnın kaş ve saç çizgisine yakın kenarlarından kıl
    da taşıyordu. Artık alnın ortasından, en temiz parçalardan alınıyor; renk dalgalanması yarıya indi.
- Aynı deri dokusu telefonlara taşındı (ortak C++, `core/src/skin_grain.cpp`): iPhone ve Android avatarı pişirdikten
  sonra boyna, omuzlara ve başın arkasına kişinin alnındaki dokuyu seriyor. Başın arkası artık tek renk değil.
  - Python'la aynı avatarda istatistik olarak karşılaştırıldı: güç, ince doku, renk dalgalanması, spektrum ve renk
    payı birbirine çok yakın (güç oranı 1,00). Yeni test eklendi.
  - Mac'te yaklaşık 1 saniye sürüyor. Uygulamalar derlendi; telefonlarda henüz denenmedi.
- Mac uygulaması: "Blendshape'ler" kartına "Elle dene" açılır bölümü eklendi. İstenen blendshape yüz bölgesine
  göre alt menülerden (Kaşlar, Gözler, Yanaklar, Burun, Çene, Ağız) seçilip 0–1 arası değer veriliyor; avatar onu
  konuşmanın, canlı yüzün ve göz kırpmanın yerine bu değerle çiziyor. Her şeklin altında ne yaptığı yazıyor.
  - "Yalnız bunlar çizilsin": öteki bütün ağırlıklar 0, şekil tek başına görünüyor. "Hepsini 0/1 yap", "Temizle".
  - Elle değer verilmişken tuvalde turuncu "Elle N blendshape" etiketi çıkıyor; listede o şekiller turuncu.
  - Ekranda denendi (`browInnerUp`, `jawOpen`, `mouthSmileLeft`). `jawOpen` 1'de ağzın içinde dişler hemen hiç
    görünmüyor (bilinen açık).
- Ağız açıkken ön dişler görünmüyordu (kullanıcı "Elle dene" ile `jawOpen`'ı denedi). Şablonun `jawOpen`'ı üst
  dudağı üst dişlerin önüne indiriyor; alt dişler alt dudağın hemen arkasında ve altında kalıyor. Şablonun kendi
  yüzü de böyle.
  - Ortak çizici artık yalnız `jawOpen`'da ağzın içini dudaklarla oynatıyor: 1'de üst kesiciler 2,5 mm, alt
    kesiciler 3 mm görünüyor (miktar her avatarda ölçülüyor). Çene kapalıyken ve gülümsemede değişiklik yok.
  - C++ Python denemesiyle piksel piksel aynı. Testler 21/21; üç uygulama derlendi; telefonlarda denenmedi.
    Önce/sonra videosu çizildi.

## 15 Aralık 2026

- Ağız açıkken yandan bakınca köşede gri bir iç deri parçası görünüyordu. İki nedeni vardı: ağız kapalıyken çekilen
  fotoğraflardaki gölge ve sakal iç yüze boyanmıştı; çizici de ağız açılınca dönen kıvrımı eski yönüyle aydınlatıyordu.
  - Ortak çizici artık dudakların iç yüzünü kişinin kendi dudak rengiyle boyuyor ve yalnız orada yüzeyin yönünü
    her ifadede yeniden hesaplıyor. Avatarı yeniden yapmak gerekmiyor.
  - İki avatarda, sekiz ağız şeklinde denendi; yüzün geri kalanı değişmedi. Testler 21/21; üç uygulama derlendi;
    telefonlarda denenmedi. Önce/sonra videosu çizildi.
- Mac canlı kipte ağız yarı açıkken avatar dişlerini kenetliyordu (kullanıcının ekran kaydı). MediaPipe yarı açık ağzı da
  kenetli dişleri de kapalı çene okuyor; 14 Aralık'taki düzeltme ikisini ayıramıyordu.
  - Ortak kod artık dişlerin ayrık olup olmadığını kamera resminin renginden ölçüyor ve çeneyi ona göre açıyor. Kenetli
    dişler kenetli kalıyor. Kullanıcının iki kaydıyla denendi.
- Canlı kipte üst dişler uzun görünüyordu (kullanıcının ekran görüntüsü). Dişin eni ve yeri doğru, sebep üst dudak: avatar
  onu yaklaşık 3 mm fazla kaldırıyordu.
  - Görünen üst dişin boyu artık kameradan ölçülüyor, avatar o kadar diş gösteriyor. Fazlalık iki kayıtta ortalama 4,0 →
    1,2 mm ve 2,8 → 0,3 mm. Dişler kısaltılmadı.
- Avatar dişlerini göstermekte çekiniyordu (kullanıcının ikinci kaydı, Mac canlı kip). Kamera açılırken gülümsenirse o yüz
  "dinlenme" sayılıyor ve sonraki her gülümsemeden düşülüyordu.
  - Artık yalnız sakin yüz sıfır sayılıyor; gülümseyerek başlanırsa ölçüm yüz gevşeyince kendiliğinden yenileniyor.
- Kişinin kendi dişleri ve dili (kullanıcının önerisi, yakın çekim video).
  - Object Capture denendi: görüntü iyi, biçim kullanılamadı (kamera açısı 8–16°; üst diş, alt diş ve dudak tek parça).
  - Yerine şablonun dişleri kişininkine göre biçimlendi, üstüne videodaki görüntüleri kaplandı (`tools/own_teeth.py`).
    Dilin dış çizgisi şimdilik elle işaretleniyor.
  - Mac kitaplığında yeni avatar: "IMG_1183 (kendi dişleri)"; eskisi duruyor. Dokusu olmayan avatarlar bayt bayt aynı.
  - Testler 21/21; üç uygulama derlendi; telefonlarda denenmedi. Önce/sonra ve konuşma videoları çizildi.
- Kirpikler göz çevresine oturmuyordu (kullanıcının ekran görüntüsü). Kişiye oturtulan kapak derisi göz küresinin yer yer
  2 mm içinde kalıyor, iris alt kapağın önüne taşıyordu; kirpikler de karta çizilmiş resimdi.
  - Ortak çizicide kapak artık her bakışta ve göz kırpmada gözün üstünden kayıyor.
  - Kirpikler tek tek tel (kapak başına 120), kapak kenarından çıkıyor. Kullanıcının kendi kirpiklerine göre yapılan düz ve
    sık hali denendi; kullanıcı eski görünümü daha güzel buldu. Oturuş korundu, görünüm eski kirpiklerinki.
  - Yedi avatarda bakıldı; yeniden yapmak gerekmiyor. Testler 21/21; üç uygulama derlendi; telefonlarda denenmedi.
    Önce/sonra videosu çizildi.
