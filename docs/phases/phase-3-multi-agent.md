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
- [ ] Preset formatı (ad, prompt şablonu, provider, mod, bağlam seçenekleri, rol)
- [ ] Hazır preset'ler: Code Review, Fix Compile Errors, Analyze Blueprint, Optimize Level, Animate Selection
- [ ] Kullanıcı preset'i ekleme/düzenleme
