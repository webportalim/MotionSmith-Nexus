# MotionSmith Nexus — Proje Dokümanları

Bu klasör, Nexus'un **ne olduğunu, nereye gittiğini ve sıradaki işin ne olduğunu** tanımlar.
Plugin kurulum ve kullanımı: [Plugins/MotionSmithNexus/README.md](../Plugins/MotionSmithNexus/README.md). Test ortamı ve derleme: [kök README](../README.md).

> Doküman yolları (`Source/`, `Bridge/` …) plugin klasörüne göredir (ADR-008).

## Dosyalar

| Dosya | İçerik | Ne zaman okunur |
|---|---|---|
| [ROADMAP.md](ROADMAP.md) | Fazlar, kilometre taşları, faz çıkış kriterleri, genel durum tablosu | Her çalışma oturumunun başında |
| [FEATURES.md](FEATURES.md) | 20 özelliğin (F01–F20) kapsamı, mevcut durumu ve kabul kriterleri | Bir özelliğe başlamadan önce |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Bileşenler, veri akışı, genişleme noktaları, değişmez kurallar | Kod yazmadan önce |
| [DECISIONS.md](DECISIONS.md) | Mimari kararlar (ADR) ve kapsamdan çıkarılan özellikler | Bir kararı sorgularken veya yeni karar alırken |
| [phases/](phases/) | Faz başına görev listeleri (checkbox) | Aktif fazda iş seçerken |

## Çalışma kuralları

1. **Tek doğru kaynak:** Özellik durumu yalnızca `FEATURES.md` içinde güncellenir; `ROADMAP.md` tablosu ona göre senkronlanır.
2. **Görev bitince:** İlgili `phases/phase-N.md` checkbox'ı işaretlenir, gerekiyorsa `FEATURES.md` durumu güncellenir.
3. **Yeni karar:** Geri dönüşü zor bir seçim (protokol, güvenlik sınırı, kapsam) `DECISIONS.md`'ye yeni ADR olarak eklenir.
4. **Kapsam dışı istek:** Listede olmayan bir özellik önce `DECISIONS.md` → *Kapsam dışı / Ertelenenler* bölümüne yazılır, sonra tartışılır.
5. **Doğrulama:** Bir özellik "✅ Tamam" sayılması için kabul kriterlerinin gerçek Editor'de (depo kökündeki test host projesi) denenmiş olması gerekir; yalnızca derlenmesi yetmez.

## Durum simgeleri

| Simge | Anlam |
|---|---|
| ✅ | Tamam — kabul kriterleri doğrulandı |
| 🟡 | Kısmi — temel var, eksikler listelendi |
| ⬜ | Başlanmadı |
| ⏸ | Ertelendi |
