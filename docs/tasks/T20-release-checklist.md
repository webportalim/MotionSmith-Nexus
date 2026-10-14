# T20 — v0.2.0 yayın kontrol listesi (Claude, 2026-10-14)

Ön koşul: **T21a (S1, S2, S3) bitti ve lider tarafından doğrulandı.** S1/S2 açıkken yayın yapılmaz.

## Paket içeriği (statik denetim yapıldı)
- [x] `FilterPlugin.ini`: `Bridge/`, `BrowserExtension/`, `README.md`, `LICENSE` dahil; `__pycache__`, `providers.local.json`, `test_bridge.py` hariç.
- [x] Eklendi: `/CHANGELOG.md`, `/Config/presets.json` (preset'ler pakete girsin diye açıkça listelendi).
- [ ] Paket sonrası doğrula: çıktı klasöründe `test_bridge.py`, `*.pyc`, `providers.local.json`, `Saved/`, `Intermediate/` **yok**; `mcp_server.py`, `editor_channel.py`, `presets.json` **var**.

## `.uplugin` (C)
- [ ] `"VersionName": "0.2.0"`, `"Version": 2`
- [ ] `"EngineVersion": "5.8.0"` (Fab/Marketplace için zorunlu)
- [ ] `"DocsURL"`, `"SupportURL"` (README/issue sayfası)
- [ ] `Description` güncel: "MCP Editor tools with human approval for Codex, Claude Code and Gemini CLI; uses local account sessions, no API keys."
- [ ] `Niagara` ve `LevelSequenceEditor` plugin bağımlılıkları kalsın (Niagara/Sequencer tool'ları için gerekli; ikisi de varsayılan açık).

## Sürüm dizgileri (C)
- [ ] `server.py` `server_version = "MotionSmithNexus/0.2"`; `mcp_server.py` `serverInfo.version = "0.2.0"`.

## Lisans
- [x] Kök ve plugin `LICENSE`: `Copyright (c) 2026 MotionSmith` eklendi; orijinal `Community example contributors` bildirimi `(original CodexForUnreal prototype)` açıklamasıyla korundu. Lisans metninin geri kalanı ve README son satırındaki atıf değişmedi.

## Paketleme (C, Editor kapalıyken)
```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin -Plugin="$PWD\Plugins\MotionSmithNexus\MotionSmithNexus.uplugin" -Package="$PWD\Saved\Package\MotionSmithNexus" -TargetPlatforms=Win64 -Rocket
```
- [ ] Uyarısız biter.

## Temiz kurulum testi (kullanıcı + C)
1. Yeni boş bir UE 5.8 projesi oluştur (Blueprint, içerik yok).
2. Paket klasörünü `<YeniProje>/Plugins/MotionSmithNexus` olarak kopyala. **Python kurma, PowerShell çalıştırma.**
3. Editor'ü aç → Window › MotionSmith Nexus → bridge kendiliğinden ONLINE olmalı.
4. Codex/Claude login'liyse: "Sahneye bir küp ekle" → onay kartı → Approve → küp var → Ctrl+Z tek adımda geri alıyor.
5. Plugin yüklü değilken proje açılıyor mu (plugin kaldırılınca hata yok)?
- [ ] Hepsi geçti.

## Depo temizliği (C)
- [x] `Depo/` içindeki dört dosya silinmeden `Backups/Depo/` altına taşındı ve hash'leri doğrulandı; `Depo/` git'ten çıkarıldı ve ignore edildi. İki Markdown belge `docs/archive/` altına kopyalandı; zip/patch dosyaları yalnız yedekte tutuluyor.
- [ ] `Content/NexusTests/` git dışında (`.gitignore`'a eklendi); `Content/Maps/NexusTest.umap` test kirliliği içermiyor.

## Yayın
- [ ] `CHANGELOG.md` tarih + T21a satırları doğrulandı → "unreleased" kaldırılır.
- [ ] `git tag v0.2.0`; paket zip'i + SHA256.
