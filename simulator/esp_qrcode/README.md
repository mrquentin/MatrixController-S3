The QR encoder behind `esp_qrcode_generate()`, unmodified from
[ESP RainMaker](https://github.com/espressif/esp-rainmaker/tree/7815a10095f870d79a54f14bd2ed28b2240c3dbc/components/qrcode).
The board gets it as a compiled library with the Arduino core, whose `qrcode.h` is the same file.

It's under the Apache License 2.0 (`LICENSE-APACHE.txt`) and contains a library under the MIT License.
`NOTICE.txt` has both notices. The simulator's page shows them with the licence under **Licences**, as
its standalone file contains the encoder; `simulator/smoke.py` checks that.
