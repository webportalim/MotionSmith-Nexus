# T20 — v0.2.0 yayın kontrol listesi (Claude, 2026-10-14)

Ön koşul: **T21a (S1, S2, S3) bitti ve lider tarafından doğrulandı.** S1/S2 açıkken yayın yapılmaz.

## Paket içeriği (statik denetim yapıldı)
- [x] `FilterPlugin.ini`: `Bridge/`, `BrowserExtension/`, `README.md`, `LICENSE` dahil; `__pycache__`, `providers.local.json`, `test_bridge.py` hariç.
- [x] Eklendi: `/CHANGELOG.md`, `/Config/presets.json` (preset'ler pakete girsin diye açıkça listelendi).
- [x] Paket sonrası doğrula: çıktı klasöründe test dosyaları, `*.pyc`, `providers.local.json`, `Saved/`, `Intermediate/`, `__pycache__/`, `HostProject/` **yok**; `mcp_server.py`, `editor_channel.py`, `task_files.py`, `captures.py`, `presets.json` **var** (2026-10-15). Filtreye bytecode/test, Saved ve Intermediate dışlamaları eklendi.

## `.uplugin` (C)
- [x] `"VersionName": "0.2.0"`, `"Version": 2`
- [x] `"EngineVersion": "5.8.0"` (Fab/Marketplace için zorunlu)
- [ ] `"DocsURL"`, `"SupportURL"` (önceki kullanıcı talebiyle şimdilik boş bırakıldı)
- [x] `Description` güncel: "MCP Editor tools with human approval for Codex, Claude Code and Gemini CLI; uses local account sessions, no API keys."
- [x] `Niagara` ve `LevelSequenceEditor` plugin bağımlılıkları kalsın (Niagara/Sequencer tool'ları için gerekli; ikisi de varsayılan açık).

## Sürüm dizgileri (C)
- [x] `server.py` `server_version = "MotionSmithNexus/0.2"`; `mcp_server.py` `serverInfo.version = "0.2.0"`.

## Lisans
- [x] Kök ve plugin `LICENSE`: `Copyright (c) 2026 MotionSmith` eklendi; orijinal `Community example contributors` bildirimi `(original CodexForUnreal prototype)` açıklamasıyla korundu. Lisans metninin geri kalanı ve README son satırındaki atıf değişmedi.

## Paketleme (C, Editor kapalıyken)
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin -Plugin="$PWD\Plugins\MotionSmithNexus\MotionSmithNexus.uplugin" -Package="$PWD\Saved\Package\MotionSmithNexus" -TargetPlatforms=Win64 -Rocket
```
- [x] Uyarısız biter (2026-10-15): RunUAT `BuildPlugin`, Win64, UE 5.8; 56 compile/link action, `ExitCode=0`, 0 uyarı. Çıktı ve doğrulama aşağıda.

## Temiz kurulum testi (kullanıcı + C)
1. Yeni boş bir UE 5.8 projesi oluştur (Blueprint, içerik yok).
2. Paket klasörünü `<YeniProje>/Plugins/MotionSmithNexus` olarak kopyala. **Python kurma, PowerShell çalıştırma.**
3. Editor'ü aç → Window › MotionSmith Nexus → bridge kendiliğinden ONLINE olmalı.
4. Codex/Claude login'liyse: "Sahneye bir küp ekle" → onay kartı → Approve → küp var → Ctrl+Z tek adımda geri alıyor.
5. Plugin yüklü değilken proje açılıyor mu (plugin kaldırılınca hata yok)?
- [ ] Hepsi geçti.

## Depo temizliği (C)
- [x] `Depo/` içindeki dört dosya silinmeden `Backups/Depo/` altına taşındı ve hash'leri doğrulandı; `Depo/` git'ten çıkarıldı ve ignore edildi. İki Markdown belge `docs/archive/` altına kopyalandı; zip/patch dosyaları yalnız yedekte tutuluyor.
- [ ] `Content/NexusTests/` git dışında (`.gitignore`'a eklendi); `Content/Maps/NexusTest.umap` test kirliliği içermiyor. **Mevcut durum:** ignore kuralı var ancak daha önce izlenen test asset'leri hâlâ git'te; harita da değişmiş durumda. Bu paketleme turunda bu dosyalara dokunulmadı.

## Yayın
- [x] `CHANGELOG.md`: T16, T17, T18 ve T19 satırları eklendi; T21a güvenlik satırları doğrulanmış davranışa güncellendi. Temiz kurulum kabulü tamamlanmadığından `unreleased` korundu.
- [ ] `CHANGELOG.md` tarih + T21a satırları doğrulandı → "unreleased" kaldırılır.
- [ ] `git tag v0.2.0` — kullanıcı talebiyle tag oluşturulmadı.
- [x] Paket ZIP'i + SHA256 oluşturuldu ve ZIP CRC doğrulandı.

## Paket doğrulama — 2026-10-15 (C)
- Paket: `Saved/Package/MotionSmithNexus-0.2.0-Win64-20261015-113953/`
- ZIP: `Saved/Package/MotionSmithNexus-0.2.0-Win64-20261015-113953.zip` (22.854.388 bayt)
- SHA256: `4dfebb4db4cd750f9e576a2cb3fa71cf1fbeab4b3c58843520d49eafd4a3028d` (ayrıca `.zip.sha256` dosyasında)
- **15/15 PASS, 125 dosya:** zorunlu/yasak dosyalar, sürüm/bağımlılıklar, preset JSON, tüm Python kaynaklarının parse/import kontrolü, paketlenmiş MCP initialize (`0.2.0`), tarayıcı JS syntax ve ZIP CRC kontrolü. Paketlenmiş Source/Bridge/veri dosyalarının hash'leri mevcut plugin dosyalarıyla eşleşiyor.
- Loglar: `Saved/T20-BuildPlugin.log`, `Saved/T20-package-validation.log`; hash manifesti ve sonuçlar: `Saved/T20-package-validation.json`.
- Paket mevcut çalışma ağacından üretildi; Gemini'nin commit edilmemiş tool kodunu da içerir. Kaynak Tools/Scripts ve harita değişiklikleri korunmuştur. DocsURL/SupportURL boş; temiz kurulum/AI kabulü bu doğrulamanın kapsamına dahil değildir.
