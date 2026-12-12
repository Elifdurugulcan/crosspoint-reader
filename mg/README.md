# MG X4C sürümü

Bu kopya, CrossPoint'e "Notlarım" ekranını, Wi-Fi ile not senkronunu ve notlu uyku ekranını ekler.

- `mg/apply.py`: değişiklikleri kaynak koda uygular (yeni dosyalar `mg/files/` altında).
- `scripts/patch_arduino_dns.py`: derleme başında `mg/apply.py`'yi bir kez çalıştırır.
- Derleme: `develop` dalına her gönderimde Actions çalışır; XTEINK X4 Classic dosyası `firmware-x4c.bin` adlı artifact'tır.

SD kart:
- `/notes.txt`: gösterilecek notlar (UTF-8)
- `/notes-url.txt`: ilk satırı, notes.txt'nin indirileceği http(s) adresi (isteğe bağlı)
