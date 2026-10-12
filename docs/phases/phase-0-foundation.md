# Phase 0 — Foundation · ✅

**Hedef:** Plugin iskeleti, bridge, provider kaydı ve relay protokolü.
**Çıkış kriteri:** Plugin UE 5.8'de derleniyor; bridge sağlık ve provider keşif kontrollerinden geçiyor.

## Tamamlananlar
- [x] UE 5.8 Win64 Editor modülü, Nomad tab (**Window > MotionSmith Nexus**)
- [x] Slate panel: provider seçimi, sohbet, Send / Team review / Stop / yeni konuşma
- [x] Seçili Actor bağlamı (`NexusEditorContext`)
- [x] Python bridge: loopback HTTP v1, token, Host/Origin doğrulama, boyut limitleri
- [x] Job kuyruğu, thread pool, timeout, iptal, kalıcı geçmiş
- [x] Codex adapter (ChatGPT login, sandbox, read-only / workspace-write)
- [x] Claude Code adapter (claude.ai login, yalnızca `Read,Glob,Grep`)
- [x] Workspace seviyesinde tek yazıcı kilidi
- [x] Tarayıcı relay uzantısı (ChatGPT, Claude, Gemini, custom)
- [x] Harici connector protokolü + `connector.py`
- [x] Test host projesi (`NexusTest` haritası) ve `LaunchTest.ps1` — *ADR-008 ile depo köküne taşındı*
- [x] BuildPlugin derleme/paketleme; 9 backend testi; JS sözdizimi kontrolü

## Açık kalanlar (Phase 1'e devredildi)
- Gerçek LLM isteği ile uçtan uca test yapılmadı
- Tarayıcı relay GUI kabul testi yapılmadı
