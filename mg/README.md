# MG X4C sürümü

`mg-notlar.patch`, CrossPoint'e "Notlarım" ekranını, Wi-Fi ile not senkronunu ve notlu uyku ekranını ekler.
`.github/workflows/mg-build.yml` bu yamayı uygular, XTEINK X4 Classic (x4c) için derler ve `firmware-x4c.bin` dosyasını bir GitHub sürümü (release) olarak yayınlar.

SD kart:
- `/notes.txt`: gösterilecek notlar (UTF-8)
- `/notes-url.txt`: ilk satırı, notes.txt'nin indirileceği http(s) adresi (isteğe bağlı)
