# Phase 4 — Advanced Workspace · ⬜

**Hedef:** Güvenli geri alma, otomatik test ve görsel bağlam.
**Çıkış kriteri:** Bir agent görevinin tüm değişiklikleri (dosya + asset) tek adımda geri alınabiliyor; PIE testi otomatik çalışıp rapor üretiyor.

**Özellikler:** F19, F11 (PIE), F07 (screenshot), F03 (gelişmiş kurtarma)

## 4.1 Rollback & Git (F19)
- [ ] Görev başında snapshot / git checkpoint
- [ ] Görev bazlı "tümünü geri al"
- [ ] Değişen dosyalar listesi ve commit mesajı hazırlama
- [ ] Binary asset'ler için yedekleme stratejisi

## 4.2 PIE otomasyonu (F11)
- [ ] PIE başlat/durdur tool'ları
- [ ] Basit test senaryosu formatı ve sonuç raporu
- [ ] Automation Test framework entegrasyonu (varsa proje testleri)

## 4.3 Görsel bağlam (F07)
- [x] Viewport screenshot'ı bağlama ekleme (Codex `--image`, Claude stream-json image; panel düğmesi + küçük resim)
- [x] Sequencer kare görüntüsü (belirli frame; MCP image bloğu)

**T18 doğrulama (2026-10-15, Codex):** 89/89 bridge testi ve uyarısız UE 5.8 compile/link PASS. Canlı Editor'de iki capture aracı başarılı/geçersiz hedefle, PNG okuma sınırı ve MCP görsel bloklarıyla doğrulandı; başlangıç/resume CLI seçenekleri dahil 20/20 kontrol PASS. Yalnız `Saved/MotionSmithNexus/captures/` okunur; link/junction, dış yol, boyut/PNG hatası ve sonradan değişen görsel reddedilir. Native payload sahte CLI ile test edildi; gerçek AI çağrısı yapılmadı. **Panel görsel kabulü ve gerçek AI görüntü yorumu bekliyor.** Loglar: `Saved/T18-build.log`, `Saved/T18-live.log`.

## 4.4 Gelişmiş kurtarma (F03)
- [ ] Editor çökmesi sonrası yarım görevlerin raporu ve devam seçeneği
