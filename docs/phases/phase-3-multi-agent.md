# Phase 3 — Multi-Agent System · ⬜

**Hedef:** Birden çok agent'ın çakışmadan, birbirine iş devrederek çalışması.
**Çıkış kriteri:** "Claude review eder → bulgular Codex'e devredilir → Codex düzeltir → build doğrular" zinciri Task Manager'da tanımlanıp kilit çakışması olmadan tamamlanıyor.

**Özellikler:** F13, F14, F15, F16, F20

> **Not:** Hedef kullanıcı çoğunlukla tek agent ile çalışıyorsa bu faz ertelenebilir; karar Phase 2 sonunda kullanım verisine göre verilir.

## 3.1 Kilit (F16)
- [ ] Dosya/asset seviyesinde kilit tablosu (bridge)
- [ ] Tool çağrılarında kilit edinme/bırakma; zaman aşımı
- [ ] Panelde kilit sahibini gösterme

## 3.2 Task Manager (F14)
- [ ] Görev modeli: durum, agent, bağımlılıklar, son eylem
- [ ] Bağımlı görev kuyruğu (ön koşul tamamlanınca başlat)
- [ ] Task Manager paneli / sekmesi

## 3.3 Paralel oturumlar (F13)
- [ ] Birden çok aktif oturumun sekme/yan yana görünümü
- [ ] Team review yanıtlarını karşılaştırma görünümü

## 3.4 Handoff (F15)
- [ ] Handoff paketi: özet, dosya listesi, bulgular, bağlam
- [ ] "Şu agent'a devret" eylemi

## 3.5 Presets (F20)
- [x] Preset formatı (ad, prompt şablonu, provider, mod, bağlam seçenekleri, rol) — *✅ canlı doğrulandı (2026-10-13): `FNexusPreset` modeli, JSON formatı (`Saved/MotionSmithNexus/presets.json` ve `Config/presets.json`)*
- [x] Hazır preset'ler: 10 hazır preset (Code Review, Fix Compile Errors, Analyze Blueprint, Optimize Level, Animate Selection, Set Up Camera Shot, Analyze Material & Shaders, Inspect Niagara System, Stage Scene Actor, Asset Refactor & Migration) — *✅ canlı doğrulandı (2026-10-13): SNexusPanel ComboBox üzerinden seçilip PromptBox, yazma izni ve bağlam ayarlarını dinamik dolduruyor*
- [x] Kullanıcı preset'i ekleme/düzenleme — *✅ `presets.json` yapılandırması ve panel entegrasyonu tamamlandı*

## Bulgular
- **2026-10-14 — Preset yazma izni (düzeltildi, Claude incelemesi):** Preset seçimi `bAllowWrites`'ı doğrudan preset'ten alıyordu; yazamayan provider seçiliyken de Edit modunu açıyor ve panel korumasını atlıyordu. Artık yalnızca seçili provider kullanılabilir ve `bCanWrite` ise açılıyor. Derlendi; görsel kontrol T05 kapsamında tekrar bakılmalı.
