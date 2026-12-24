# face_db: lưu mẫu khuôn mặt trong flash
idf_component_register(SRCS "main.cpp" "thiet_bi.cpp" "kho.cpp" "hang_doi.cpp" "mang.cpp" "camera.cpp" "web.cpp" "cua.cpp" "tai_cho.cpp" "bang_o.cpp" "bo_dau.cpp" "face_db.cpp"
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "trang.html" "mo_cua.html"
                       REQUIRES json mbedtls mqtt lwip nvs_flash esp_wifi esp_netif esp_event esp_timer esp_driver_gpio esp_driver_i2c esp_driver_uart esp_driver_usb_serial_jtag esp_app_format
                                esp_http_server human_face_recognition esp32-camera fatfs vfs)
