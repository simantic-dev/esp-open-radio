# blehr

Espressif's NimBLE Heart Rate sensor (`bluetooth/nimble/blehr`, ESP-IDF v5.4.4,
Apache-2.0, Copyright Espressif Systems (Shanghai) CO., LTD.; their licence
headers are kept) running on the open controller. Changes are limited to lines
marked `esp-open-radio` in `main/main.c`, `main/CMakeLists.txt`,
`CMakeLists.txt` and `sdkconfig.defaults`.

What any stock NimBLE example needs: the controller component on the build path
(`EXTRA_COMPONENT_DIRS "../../components"`), `CONFIG_BT_CONTROLLER_DISABLED=y`
in `sdkconfig.defaults`, and one call before `nimble_port_init()`:

    uint8_t addr[6]; esp_read_mac(addr, ESP_MAC_BT);
    ESP_ERROR_CHECK(blecore_nimble_init(addr));

Build and run: `idf.py set-target esp32c3 && idf.py build flash monitor`, then
connect to `blehr_sensor_1.0` with a heart-rate app or nRF Connect.
Result on an iPhone 17 / iOS 26.6: E161.
