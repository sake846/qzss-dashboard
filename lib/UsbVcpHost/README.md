# USB serial host drivers

`UsbVcpDriver` uses Espressif's ESP-IDF USB Host CDC-ACM and VCP drivers for
CDC-ACM, CH340/CH341, CP210x, and FTDI FT231/FT232 adapters. `UsbVcpStream`
adapts the driver to Arduino's `Stream` interface and allows the GNSS baud
probe to change line coding while the adapter remains connected.

The host/VCP driver sources are vendored from
[bertmelis/USBHostSerial](https://github.com/bertmelis/USBHostSerial), based on
ESP-IDF ESP32-P4-compatible USB Host components. The source snapshot is commit
`3608e9a9e2680a2001f82b91421c8830399ebf43`. Bert Melis' wrapper is MIT licensed;
the Espressif CDC/VCP sources are Apache-2.0 licensed. The corresponding license
texts are included beside this file.
