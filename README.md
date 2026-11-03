<div align="center">

<img src="Plugins/MotionSmithNexus/Resources/Icon128.png" width="128" height="128" alt="MotionSmith Nexus Logo" />

# MotionSmith Nexus
### AI Pair Programming & Multi-Agent MCP Workflow for Unreal Engine 5.8

[![Unreal Engine](https://img.shields.io/badge/Unreal%20Engine-5.8-313131?logo=unrealengine&logoColor=white)](https://www.unrealengine.com/)
[![Platform](https://img.shields.io/badge/Platform-Windows%20x64-blue.svg)](https://microsoft.com/windows)
[![Release](https://img.shields.io/badge/Release-v0.2.0-success.svg)](https://github.com/webportalim/MotionSmith-Nexus/releases)
[![License](https://img.shields.io/badge/License-MIT-orange.svg)](LICENSE)
[![Website](https://img.shields.io/badge/Website-MotionSmith%20Nexus-purple.svg)](https://motionsmithai.blogspot.com/p/motionsmith-nexus.html)

**MotionSmith Nexus**, Unreal Engine 5.8 editörünü yerel AI kodlama araçlarına (**Codex CLI**, **Claude Code**, **Gemini / Antigravity CLI**) bağlayan, Model Context Protocol (MCP) tabanlı, güvenli ve insan kontrollü bir AI asistanı ve otomasyon eklentisidir.

[Web Sitesi & Detaylı Dokümantasyon](https://motionsmithai.blogspot.com/p/motionsmith-nexus.html) • [Kurulum Kılavuzu](#kurulum--hızlı-başlangıç) • [Özellikler](#özellikler) • [Mimari](#mimari)

---

</div>

## 🌟 Öne Çıkan Özellikler

* 🔐 **Sıfır API Anahtarı & %100 Yerel (Privacy-First):** Ücretli API anahtarı istemez, buluta veri göndermez. Bilgisayarınızda halihazırda oturum açmış olduğunuz yerel aboneliklerinizi (`codex login`, `claude auth login`, `agy login`) kullanır.
* 🛡️ **İnsan Onay Mekanizması (Approval Flow):** AI ajanlarının editör üzerinde yapacağı tüm yazma/değişiklik işlemleri (`spawn_actor`, `set_transform`, `create_blueprint` vb.) panelde onay kartı olarak bekler. Siz onaylamadan hiçbir sahne veya asset mutasyonu gerçekleşmez.
* 🛠️ **35+ Yerleşik Unreal Editor MCP Aracı:**
  * **Aktör & Sahne:** Aktör oluşturma, transform değiştirme, yeniden adlandırma, hiyerarşik bağlama (attach), seçimi okuma.
  * **Asset Yönetimi:** Arama, referans analizi, çoğaltma, yeniden adlandırma, kaydetme, kaydedilmemiş (dirty) paketleri denetleme.
  * **Cinematics & Sequencer:** LevelSequence oluşturma, aktör bağlama, keyframe atama, CineCamera shot ve kamera cut ekleme, frame bazlı animasyon denetimi.
  * **Blueprint & Grafik:** Yeni Blueprint oluşturma, değişken ve fonksiyon düğümleri ekleme, derleme ve hata listesi alma.
  * **Görsel & Render:** Viewport ve Sequencer karelerini yakalama (frame capture), materyal ve Niagara sistem analizleri.
  * **Test & Otomasyon:** PIE başlatma/durdurma ve Unreal Engine otomasyon testlerini asenkron çalıştırma.
* ↩️ **Garantili Geri Alma (Task Undo):** Onaylanan her yazma işlemi tek bir Unreal Engine Transaction adımı olarak kaydedilir; tek tıkla veya Ctrl+Z ile eski haline döner.
* 📸 **Görsel Bağlam (Visual Context):** Aktif editör penceresini veya Sequencer karelerini tek tuşla prompt bağlamına görsel olarak ekleyin.
* 🎯 **Hazır Preset Şablonları:** Code Review, Blueprint Hata Çözümü, Sahne Optimizasyonu, Kamera Kurulumu gibi 10 farklı hazır prompt şablonunu çalışma zamanında dinamik kullanın.
* ⚙️ **Gelişmiş Proje Ayarları:** `Project Settings > Plugins > MotionSmith Nexus` üzerinden izinli içerik yollarını (`/Game`), HTTP zaman aşımını ve bağlam bütçelerini özelleştirin.

---

## 🏗️ Mimari

Nexus, Unreal Engine ana iş parçacığını (game thread) asla dondurmayacak şekilde asenkron ve çok katmanlı bir yapıyla tasarlanmıştır:

```mermaid
flowchart TD
    Editor[Unreal Editor 5.8] <--> SlatePanel[SNexusPanel / Slate UI]
    SlatePanel <--> BridgeClient[FNexusBridgeClient / HTTP v1]
    BridgeClient <--> Loopback[127.0.0.1 Loopback Bridge / Python 3]
    Loopback <--> MCPServer[Nexus MCP Server / 35+ Tools]
    MCPServer <--> Executor[C++ FNexusEditorToolExecutor]
    Executor <--> Engine[Engine / Sequencer / Blueprints / PIE]
    Loopback <--> Codex[Codex CLI / ChatGPT]
    Loopback <--> Claude[Claude Code / Claude.ai]
    Loopback <--> Gemini[Gemini & Antigravity CLI]
```

* **Dahili Python Köprüsü:** Ayrı bir Python kurulumu veya konsol komutu gerektirmez; Unreal Engine'in kendi gömülü Python çalışma ortamını otomatik olarak başlatır.
* **Yetki İzolasyonu:** İstemci/relay token'ları ile Editör yetkileri birbirinden ayrılmıştır. Dışarıdan veya izinsiz bir istemci asla doğrudan editör yazma işlemi başlatamaz.

---

## 🚀 Kurulum & Hızlı Başlangıç

### Yöntem A: Hazır Paketi Kullanma (Önerilen)
1. [`dist/MotionSmithNexus-0.2.0-Win64-Prebuilt.zip`](https://github.com/webportalim/MotionSmith-Nexus/releases) arşivini indirin.
2. Arşiv içerisindeki `MotionSmithNexus` klasörünü Unreal projenizin `Plugins/` dizinine kopyalayın:
   ```text
   Projeniz/
   └── Plugins/
       └── MotionSmithNexus/
           ├── Binaries/
           ├── Bridge/
           ├── Config/
           ├── Resources/
           ├── Source/
           └── MotionSmithNexus.uplugin
   ```
3. Unreal Editor 5.8'i açın.
4. Üst menüden **Window > MotionSmith Nexus** sekmesini açın. Köprü otomatik olarak `BRIDGE ONLINE` durumuna geçecektir.

### Yöntem B: Kaynaktan Derleme
```powershell
git clone https://github.com/webportalim/MotionSmith-Nexus.git
cd MotionSmith-Nexus
# Win64 için paketi derleyin:
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin -Plugin="$PWD\Plugins\MotionSmithNexus\MotionSmithNexus.uplugin" -Package="$PWD\dist\MotionSmithNexus" -TargetPlatforms=Win64 -Rocket
```

---

## 💻 CLI Ön Koşulları

Nexus, yerel hesabınızla oturum açmış olduğunuz CLI ortamlarıyla konuşur:

* **Codex (ChatGPT):** `codex login`
* **Claude Code:** `claude auth login`
* **Gemini / Antigravity:** `agy auth login` veya `gemini auth login`

CLI'larınız giriş yapıldığı anda Nexus panelindeki sağlayıcı listesinde yeşil olarak algılanacak ve seçilebilir hale gelecektir.

---

## 📁 Dizin Yapısı

```text
├── Config/                      # Host proje yapılandırmaları
├── Content/                     # Test haritaları ve örnek varlıklar
├── Plugins/
│   └── MotionSmithNexus/        # Dağıtılan Unreal Engine Eklentisi
│       ├── Binaries/            # Derlenmiş Win64 ikili dosyaları (.dll, .modules)
│       ├── Bridge/              # Yerel Python loopback bridge ve MCP sunucusu
│       ├── Config/              # presets.json ve FilterPlugin.ini
│       ├── Resources/           # Eklenti simgesi (Icon128.png)
│       ├── Source/              # Slate panel, C++ MCP Tool Executor ve araçlar
│       └── MotionSmithNexus.uplugin
├── dist/                        # Fab ve Win64 yayın arşivleri
├── docs/                        # Mimari kararlar (ADR), denetimler ve görev listesi
└── LaunchTest.ps1               # Test ortamı hızlı başlatma betiği
```

---

## 🔒 Güvenlik İlkeleri (Security & Safety)

1. **Yol Sınırlandırması:** AI ajanları varsayılan olarak yalnızca `/Game` içerik yolu altına varlık yazabilir. Sistem veya motor dizinlerine müdahale engellenir.
2. **Kapanış Temizliği (Ephemeral Chat Lifecycle):** Editör kapandığında veya köprü yeniden başladığında konuşma geçmişi ve geçici promptlar temizlenir; kimlik bilgileri bellekte güvenle korunur.
3. **Yıkıcı İşlem Koruması:** `delete_actor` veya `delete_asset` gibi işlemler Project Settings üzerinden zorunlu onaya tabi tutulabilir.

---

## 👤 Geliştirici & Lisans

* **Geliştirici:** Sertan Koç ([MotionSmith](https://motionsmithai.blogspot.com/p/motionsmith-nexus.html))
* **Web Sitesi:** [https://motionsmithai.blogspot.com/p/motionsmith-nexus.html](https://motionsmithai.blogspot.com/p/motionsmith-nexus.html)
* **Lisans:** Bu proje [MIT Lisansı](LICENSE) kapsamında sunulmaktadır.
