# Phase 1 — Functional MVP · ✅ (2026-10-14)

**Hedef:** Panelden gerçek agent'larla güvenilir, anlaşılır, günlük kullanılabilir sohbet.
**Çıkış kriteri:** Test host projesinde Codex ve Claude Code ile gerçek istek → akan yanıt → durdur → Editor'ü yeniden başlat → aynı konuşmaya devam akışı sorunsuz çalışıyor.

**Özellikler:** F01, F02, F03, F04, F05, F12, F17 (temel), F07 (temel)

> **Durum (2026-10-11):** Phase 1 kodu tamam. UE 5.8 derlemesi temiz (0 uyarı), 17 bridge testi geçiyor. **Kalan tek iş: 1.1 kabul testi.**

## 1.1 Kabul testi (önce bu)
- [x] Codex: read-only soru ("seçili Actor'leri açıkla") → yanıt
- [x] Codex: write modu ile küçük dosya değişikliği → değişiklik diskte doğrulandı
- [x] Claude Code: read-only soru → yanıt
- [x] Team review: iki provider'a aynı soru → iki yanıt ayrı görünüyor
- [x] Stop: uzun bir istek iptal ediliyor, process kalmıyor
- [x] Tarayıcı relay: ChatGPT sekmesiyle bir tam tur
- [x] Bulunan hatalar bu dosyanın altına "Bulgular" olarak yazıldı
 — *✅ kullanıcı tarafından tamamlandı (2026-10-14)*
## 1.2 Session Management (F03) — kod tamam, Editor kabul testi bekliyor
- [x] Bridge: konuşma listesi endpoint'i (`GET /v1/conversations`, `/rename`, `/delete`)
- [x] Panel: konuşma listesi (başlık, tarih, provider'lar)
- [x] Listeden seçip devam etme (Codex `resume`, Claude `--resume`) — *gerçek hesapla resume doğrulanmadı*
- [x] Konuşma silme (onay diyaloğu) / yeniden adlandırma

## 1.3 Connection Manager (F04, F02) — kod tamam, Editor kabul testi bekliyor
- [x] Provider descriptor'a `version`, `account_kind`, `last_error` alanları
- [x] Panelde "Workspace & connections" altında provider durum tablosu
- [x] Kullanılamayan provider açılır listede pasif + neden (tooltip)
- [x] Hata normalizasyonu: CLI yok / login yok / kota / timeout → kullanıcı mesajı
- [x] Bridge kapalıysa panelde başlatma talimatı
- [x] Ek: provider başına model ve düşünme düzeyi (effort) seçimi; seçim `panel.json`'da saklanıyor

## 1.6 Plugin gibi çalışma (F04) — ADR-008 sonrası açıldı
- [ ] Panel açılınca bridge'i plugin klasöründen (`Bridge/server.py`) gizli süreç olarak otomatik başlat; Editor kapanınca durdur; çalışan ve güncel bir bridge varsa yeniden kullan
- [ ] Bridge için UE'nin gömülü Python'unu kullan (`Engine/Binaries/ThirdParty/Python3/Win64/python.exe`); ayrı Python kurulumu gereksinimini kaldır
- [ ] Kurulum = plugin'i `Plugins/` altına kopyala + Editor'ü aç; README'den PowerShell adımı kalksın

## 1.4 Log & Error Feed (F12) — kod tamam, Editor kabul testi bekliyor
- [x] Bridge log + panelde son 50 satır (`GET /v1/logs`; prompt ve token loglanmıyor)
- [x] "Include Output Log errors" bağlam seçeneği (son 20 uyarı/hata, mesaj başına 256 karakter)

## 1.5 Panel & izinler (F05, F17, F01) — kod tamam, Editor kabul testi bekliyor
**Son dar düzeltme (2026-10-12):** Çağrı/sonuçlar chat'ten gizlenip Activity'ye alındı. Desktop PATH'i olmadan eski CLI seçimi giderildi; Refresh connections model kataloğunu da yeniler. PATH bağımsız GPT-6.1 Sol katalog kontrolü, 44/44 bridge testi ve uyarısız build/link PASS; yeni UI görsel kabulü ayrı.
**2026-10-12:** Kullanıcı ekran görüntülerindeki taşma ve kullanılabilirlik sorunları için panel yeniden düzenlendi. Taslak başarılı gönderimde temizlenir; Copy reply/Copy chat ve Bridge aç/kapat eklendi. Detay bölmeleri sohbet/composer üzerine taşmaz. Codex CLI seçimi ile katalog aynı executable'a bağlandı (yerel güncel sürüm 0.162.0-alpha.17.2; GPT-6.1 Sol katalogda). Uyarısız build/link, 43/43 bridge, 24/24 E2E ve 33/33 tool PASS. UI kopyalama, aç/kapat ve dar dock görsel kabulü kullanıcıda; gerçek model inference bu tur çalıştırılmadı.
- [x] Mesajlarda kod bloğu biçimlendirme + "Copy code" / "Copy message"
- [ ] Olay tiplerinin ayrışması (metin / tool çağrısı / durum / hata) — *kısmi: message/error/completed/cancelled ayrışıyor; CLI tool çağrıları henüz olay olarak çıkarılmıyor → Phase 2 kanalıyla birlikte*
- [x] "Allow file edits" yalnızca yazabilen provider seçiliyken aktif
- [x] Edit modunda görünür gösterge (altın renkli seçenek + "Send · Edit" butonu)
- [x] Bağlam önizleme: "Context preview" bölümü, gönderilen bağlamın aynısı

## Bulgular
- **2026-10-11 — Provider durumu görünürlüğü (düzeltildi):** Claude Code `signed_out` (CLI'da `claude auth login` yapılmamış), relay'ler eşleşmemiş veya CLI bulunamadığında açılır liste öğelerinde kısa neden doğrudan etiket üzerinde gösteriliyor (ör. "Claude Code — login gerekli (claude auth login)", "ChatGPT Browser — eklenti eşleşmedi"). `SNexusPanel.cpp` güncellendi (derlendi; görsel kontrol kullanıcıda).
