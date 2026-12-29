# JumpListParser

[English](README.md) · **Türkçe**

JumpListParser, Windows'un jump list'lerindeki dosya, klasör ve görevleri gösterir: ne açılmış, hangi programla ve ne zaman. Dosya sonradan silinmiş olsa bile görünür. FiveM ve diğer oyunlarda manuel PC kontrolü için yapıldı.

made by Nors

## Kullanım
`build\JumpListParser.exe`'yi çalıştır. Windows yönetici izni ister, çünkü tüm kullanıcıların listelerini okur. Windows 10 veya 11 (64 bit) yeterli, başka bir şey gerekmez. Program sadece okur: listelerdeki hiçbir dosyayı açmaz, değiştirmez veya silmez.

## Neler gösterir
- **Last Opened**: O programın dosyayı en son açtığı saat. Programların kendi yaptığı listelerde saat yoktur.
- **Application**: Listenin ait olduğu program. Windows sadece bir numara (App ID) tutar; ad, bu numara PC'deki programlarla karşılaştırılarak bulunur. Sadece numara görünüyorsa PC'de hangi program olduğunu gösteren bir şey yoktur, örneğin program silinmiştir.
- **Status**: On disk (diskte), Modified (açıldıktan sonra değişmiş program), Not on disk (diskte yok), No drive (disk şu an takılı değil) veya Network (ağda, kontrol edilmez).
- **Path**: Dosyanın bulunduğu yer ve varsa parametreleri.
- **Detaylar** (kayda sağ tık > **Show details**): kayıttaki diğer her şey. Açıldığı andaki boyut ve tarihler, diskin adı ve seri numarası, ağ yolu, PC'nin adı ve ağ adresi, liste dosyası gibi.

Turuncu adlar, listesinden silinmiş ve kurtarılmış kayıtlardır.

## Filtreler
Açık olan filtreler birlikte çalışır: **Programs** + **Not on disk**, silinmiş programları gösterir.

| Filtre | Ne gösterir |
|---|---|
| Not on disk | Silinmiş, taşınmış, adı değişmiş veya takılı olmayan bir diskteki dosyalar |
| On disk | Hâlâ yerinde duran dosya ve klasörler |
| Programs | Programlar ve scriptler (`.exe`, `.dll`, `.bat`, `.ps1`, `.lua`, `.ahk` ...) |
| USB drive | USB bellekten veya hafıza kartından açılan dosyalar. Çoğu USB hard disk sabit disk sayılır, onlar çıkmaz |
| Since logon | Kullanıcının son oturum açışından beri açılan dosyalar |
| Recovered | Listeden silinmiş ama kurtarılabilen kayıtlar. Saatleri yoktur. Windows da eski kayıtları kendisi siler |
| Custom lists | Programların kendi yaptığı listeler: görevleri ve kendi son kullanılanları |

Arama kutusu bir kaydın tüm değerlerinde arar.

## JumpList Bypass
**JumpList Bypass** butonu, jump list'lerin silindiğine, boşaltıldığına veya kaydın engellendiğine dair izleri arar:

| Kontrol | Neye bakar |
|---|---|
| Jump lists deleted | Journal'daki silinen veya adı değiştirilen listeler. Aynı anda birkaç tane silinmişse FAIL verir |
| Journal reset | Journal silinip yeniden oluşturulmuş veya küçültülmüş mü? PC açıldıktan sonra yeniden oluşturulmuşsa FAIL verir |
| Folder missing or made again | Her kullanıcı için listelerin klasörü |
| Recording turned off | Her kullanıcı için, oturumu kapalı olanlar dahil, "son açılan öğeler" ayarı ve kaydı durduran ilkeler |
| Lists emptied | Önceden kaydı olan ama şimdi boş olan listeler |
| Files made read-only | Windows'un yazamadığı (salt okunur) listeler |
| Damaged lists | Boş veya bozuk dosyalar |
| Record history | Çok az kayıt veya Windows'tan çok daha yeni liste dosyaları |
| Recording stopped | Son 7 günde yeni kayıt olmaması |

FAIL açık bir işarettir, WARN "yakından bak" demektir. Temizlik ve tweak programları da bunların bazılarına yol açar, bu yüzden hiçbiri tek başına kanıt değildir.

## Kontroller
- Sıralamak için sütun başlığına tıkla, genişlik için iki başlığın arasındaki çizgiyi sürükle.
- Sağ tık ile detayları göster veya kopyala, dosyanın klasörünü, özelliklerini ya da listenin klasörünü aç. Çift tıklama da klasörü açar.
- Kopyalanmış listeleri okumak için bir jump list dosyasını, klasörü veya `.zip`'i pencereye sürükle. `JumpListParser.exe <yol>` da aynısını yapar. **Back to this PC** geri döner. Kopya dosyalar bu PC'nin diskiyle karşılaştırılmaz.
- Tuşlar: F5 yenile · Ctrl+F ara · Ctrl+C seçili kaydı kopyala · Enter detaylar · oklar, PgUp, PgDn, Home, End gezinme · Esc kapat.

Program beklenmedik şekilde kapanırsa exe'nin yanına `JumpListParser-error.txt` yazar.

## Derleme
Hiçbir üçüncü parti kütüphane kullanmaz, sadece Windows'un kendisini kullanır. MinGW-w64 ile `build.bat` (Windows) veya `./build_mingw.sh` (Linux) çalıştır.

- `src/core`: liste dosyaları, kısayollar, kurtarma ve App ID'ler. `tests/selftest.cpp` bunları test eder.
- `src/win`: PC'yi okuma, program adları, diskteki dosyalar, bypass kontrolleri ve pencere.
