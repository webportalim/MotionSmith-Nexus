# Yol Haritası

> **Vizyon:** Unreal Editor içinde, kullanıcının mevcut AI hesaplarını (Codex, Claude Code, Gemini, tarayıcı sohbetleri) tek panelden kullanan; Editor bağlamını anlayan, güvenli şekilde değişiklik yapan ve birden çok agent'ı koordine eden çalışma alanı.
>
> **Odak:** MotionSmith adı gereği animasyon/Sequencer iş akışları birinci sınıf vatandaştır.

Son güncelleme: 2026-10-12 · Plugin sürümü: 0.1.0 (Beta) · Hedef: UE 5.8 / Win64

## Fazlara genel bakış

```mermaid
flowchart LR
    P0[Phase 0<br/>Foundation<br/>✅] --> P1[Phase 1<br/>Functional MVP<br/>✅]
    P1 --> P2[Phase 2<br/>Unreal Integration<br/>🟡 çıkış kriteri ✅]
    P2 --> P3[Phase 3<br/>Multi-Agent]
    P3 --> P4[Phase 4<br/>Advanced Workspace]
```

| Faz | Hedef | Çıkış kriteri | Durum |
|---|---|---|---|
| [Phase 0 — Foundation](phases/phase-0-foundation.md) | Plugin iskeleti, bridge, provider kaydı, browser relay | Plugin derleniyor, bridge sağlık kontrolünden geçiyor | ✅ |
| [Phase 1 — Functional MVP](phases/phase-1-mvp.md) | Gerçek bir agent ile panelden uçtan uca güvenilir sohbet | Codex ve Claude Code ile gerçek istek → yanıt → durdur → devam et akışı test host projesinde doğrulandı | ✅ |
| [Phase 2 — Unreal Integration](phases/phase-2-unreal.md) | Agent'ların Editor'ü okuyup güvenli şekilde değiştirebilmesi | Agent onaylı bir diff ile asset/Actor/Sequencer değişikliği yapıp build ile doğrulayabiliyor | 🟡 |
| [Phase 3 — Multi-Agent](phases/phase-3-multi-agent.md) | Birden çok agent'ın çakışmadan ortak iş yapması | İki agent bağımlı görevleri kuyrukta, kilit çakışması olmadan tamamlıyor | ⬜ |
| [Phase 4 — Advanced Workspace](phases/phase-4-advanced.md) | Geri alma, otomatik test, görsel bağlam | Hatalı bir agent değişikliği tek adımda geri alınabiliyor; PIE testi rapor üretiyor | ⬜ |

## Özellik × Faz matrisi

Ayrıntılar: [FEATURES.md](FEATURES.md)

| ID | Özellik | Faz | Durum |
|---|---|---|---|
| F01 | Multi-Agent Support | 1 (+2 Gemini CLI) | 🟡 |
| F02 | Native CLI Integration | 1 | 🟡 |
| F03 | Session Management | 1 | 🟡 |
| F04 | Connection Manager | 1 | 🟡 |
| F05 | Dockable AI Workspace | 1 | 🟡 |
| F06 | MCP Tool Bridge | 2 | 🟡 — T02 standart input/alias ve katalog örnekleri canlı doğrulandı |
| F07 | Context Awareness | 2 (temel: 1) | 🟡 |
| F08 | Scene & Asset Tools | 2 | 🟡 |
| F09 | Graph Tools | 2 | 🟡 — T04 Blueprint zinciri canlı; Material/Niagara ve T06 bekliyor |
| F10 | Sequencer & Animation Tools | 2 | 🟡 |
| F11 | Build & Validation | 2 (PIE: 4) | 🟡 — T04 runner 31 PASS / 0 FAIL / 0 SKIP; Live Coding/T06 bekliyor |
| F12 | Log & Error Feed | 1 | 🟡 |
| F13 | Parallel Sessions | 3 (temel: 0) | 🟡 |
| F14 | Task Manager | 3 | ⬜ |
| F15 | Agent Handoff | 3 | ⬜ |
| F16 | Resource Locking | 3 (temel: 0) | 🟡 |
| F17 | Permission System | 1 → 2 | 🟡 — T01 hedef ayrımı canlı doğrulandı; T05/T06 kabulü bekliyor |
| F18 | Diff Preview | 2 | ⬜ |
| F19 | Rollback & Git | 4 | ⬜ |
| F20 | Prompt Presets | 3 | ✅ — T15 10 hazır preset, panel ComboBox seçicisi ve JSON yapılandırması canlı doğrulandı |

## Sıradaki işler
**Son kullanıcı kabulü:** Panel T05 ve Codex resume izin regresyonu testi başarılı bildirildi; commit/yedek onaylandı. T06'nın Claude Code ve bütün senaryo kapsamı açık; Phase 1/2 henüz kapanmadı.
Son dar düzeltme: çağrı/sonuçlar yalnız Activity'de; model keşfi Editor'ün PATH'inden bağımsız. GPT-6.1 Sol katalogda; 44/44 bridge testi ve uyarısız build/link PASS. T05 güncel görsel kabulü açık.
2026-10-12 panel güncellemesi uygulandı: sohbet odaklı düzen, ayrı detay bölmesi, Send taslak temizliği, Copy reply/Copy chat ve Bridge aç/kapat. Codex CLI/katalog eşleştirildi; GPT-6.1 Sol katalogda. Uyarısız build/link, 43 bridge testi, 24/24 E2E ve 33/33 tool PASS; güncel UI'nin kullanıcı kabulü T05'te bekliyor.

Tüm kalan işler sıralı olarak **[tasks/QUEUE.md](tasks/QUEUE.md)** içinde (T01–T21). Lider: Codex — prosedür **[tasks/LEAD.md](tasks/LEAD.md)**. **T01–T04 tamamlandı.** T04: 39 bridge testi, uyarısız derleme, e2e 24/24 ve son runner 31 PASS / 0 FAIL / 0 SKIP; Blueprint compile hata listesi ve varlık koruması doğrulandı. Sıradaki görev: **T05** (panel onay kartı/tool olayları ve proje ayarlarının kullanıcı görsel kabulü).

## Riskler
T10 kapandı (2026-10-12): bridge 39/39, uyarısız derleme/link, E2E 24/24, tüm araçlar 33/33 PASS; Material Instance ve Niagara Emitter ayrıca doğrulandı. Phase 2 T05–T09 kabul/uygulama işleri açık; Phase 3 uygulamasına geçilmedi.
T10 son kontrol: derleme uyarısız, bridge 39/39, E2E 24/24, canlı runner 32 PASS / 0 FAIL / 1 Niagara SKIP. Niagara okuması ayrı mevcut motor assetinde PASS; SKIP, search_assets yanlış sınıf paketi nedeniyle. Gemini'nin sonraki dar işi sınıf filtresi ve runner discovery hata ayrımı (2026-10-12).
T10 teslimi Material root-input tür hatası nedeniyle derlenmedi (2026-10-12); Niagara bağımlılığı lider tarafından eklendi. Yeni canlı kabul öncesinde Gemini'nin T10 dar düzeltmesi gerekiyor. Önceki T02/T03/T04 kabul kayıtları bu tur yeniden sınanmadı.
T04 canlı kabulü tamamlandı (2026-10-12): runner 31 PASS / 0 FAIL / 0 SKIP. Blueprint başarılı mutasyon/compile ve gerçek hata listesi testleri geçti; kullanıcı görsel kabulü ve gerçek AI/CLI testi T05/T06'da.

| Risk | Etki | Önlem |
|---|---|---|
| CLI'ların JSON çıktı formatı sürümler arasında değişir | Adapter kırılır | Adapter başına sürüm kontrolü + `test_bridge.py`'de kayıtlı örnek çıktılar |
| Abonelik kotaları / hız limitleri | Paralel kullanım engellenir | Hata mesajlarını normalize edip panelde net göstermek |
| UE 5.8 MCP/toolset altyapısının kapsamı belirsiz | Phase 2 mimarisi değişebilir | Phase 2 başında zaman kutulu araştırma (ADR-007) |
| Editor işlemleri game thread'de çalışmak zorunda | Uzun işlemler Editor'ü dondurur | Tool çağrılarını küçük, iptal edilebilir adımlara bölmek |
| Agent'ın asset'i bozması | Veri kaybı | Phase 2'de diff + onay; Phase 4'e kadar kaydetmeden önce yedek |
