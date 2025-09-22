# Tea Orders (Supabase + GitHub Pages + CYD)

- **Supabase URL:** https://bhafjanccabvsoekrzgd.supabase.co
- **Anon Key:** eyJhbGci...pN2aGPoc

## Pages
- `index.html` — Sipariş formu (oda + içecek + adet + not)
- `chef.html` — Şef paneli (giriş ile durum güncelleme)
- `status.html` — Okuma panosu (login gerektirmez)
- `cyd_supabase_chef.ino` — CYD şef ekranı

## Veritabanı Alanı (gerekli migration)
Aşağıdaki SQL'i Supabase **SQL Editor**'da çalıştır:

```sql
alter table public.orders add column if not exists item text not null default 'Çay';
create index if not exists orders_item_idx on public.orders(item);
```

> Not: Var olan kayıtlar için `item` değeri otomatik **'Çay'** olur.

## Hosting
- Bu dosyaları public GitHub repo'ya koy → **Pages**'i aç (branch: `main`, folder: `/`).
- Supabase **CORS** ve **Auth Redirect URLs**'e GitHub Pages domainini ekle.

## CYD
- `WIFI_SSID`, `WIFI_PASS`, `CHEF_EMAIL`, `CHEF_PASSWORD` değerlerini girip yükle.
- Ekranda içecek tipi de listelenir.
