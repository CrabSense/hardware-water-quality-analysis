# WF04 — vận hành firmware production để demo trên Web

Dùng hồ sơ cấu hình và các giá trị đã đo, hiệu chuẩn, nghiệm thu của chính trạm. Hướng dẫn này nối firmware với luồng **Vận hành WaterBench** trên Web. [Đối chiếu hướng dẫn bộ test và code](WF04_ASSAY_AUDIT.md) ghi rõ các bước đã xác nhận từ ảnh ngày 07/12/2026: NO2 5 phút, NO3 có bột và 2 phút, NH3/NH4 10 phút.

## 1. Chọn đúng cặp firmware

| Môi trường | Mục đích |
| --- | --- |
| `eitek-production` + `slave-production` | Chạy WF04 với tải thật: ESP-NOW giữa hai board, TLS tới Kiosk, các assay và bộ rửa có giám sát. |
| `eitek-master` + `esp32-slave` | Build mặc định; output và RS485 bị khóa. |
| `*-wifi-onboarding` | Đăng ký/kiểm tra kết nối Wi-Fi, output bị khóa. |
| `*-espnow-flow`, `*-espnow-dryrun`, `*-espnow-sensor`, `*-gpio-bench`, `esp32-slave-sensor-check`, `esp32-camera-bench` | Các image kiểm tra riêng; không dùng thay cặp production trong demo Web. Flow simulation từ chối production gateway và không dùng chung kho hiệu chuẩn production. |

Build hai target từ cùng revision sau khi khôi phục đúng các file local của trạm:

```sh
pio run -e eitek-production
pio run -e slave-production
```

Đây là lệnh build. Khi cập nhật thiết bị, dùng quy trình nạp đã nghiệm thu và kiểm tra đúng cổng của từng board. Master là EITEK 4 MB flash; slave là ESP32-S3 N16R8, 16 MB flash/8 MB PSRAM. Camera ở USB OTG của slave; USB-UART dùng bảo trì/log 115200 baud. Giữ guard ngăn build legacy root sketch.

## 2. Khôi phục cấu hình local của trạm

Ba file dưới đây đã được Git ignore. Giữ chúng và binary chứa credential trong nơi lưu cấu hình riêng của trạm.

| File trong `firmware/shared/` | Giá trị cần giữ đúng |
| --- | --- |
| `WaterBenchProduction.local.h` | `WQ_FLOW_HARDWARE_CONFIRMED=1` theo hồ sơ đã nghiệm thu; `WQ_ACTIVE_LEVEL` theo polarity đã đo của từng board; thông số sensor bên dưới. Thiếu xác nhận/polarity thì production cố ý không compile. |
| `WaterBenchWifi.local.h` | SSID/password, Kiosk host/port và CA khớp certificate; khóa TLS 64 ký tự hex khác nhau cho master/slave; HTTPS origin nếu dùng tự đăng ký; NTP truy cập được để kiểm tra ngày certificate. |
| `EspNowKeys.local.h` | Đúng MAC/role, PMK, LMK và AUTH của cặp board đã cấp phát. Thiếu/sai provisioning thì radio không sẵn sàng. |

Nếu dùng cùng header để build cả hai target, chọn giá trị theo role đã định nghĩa (`WQ_WIFI_MASTER` bằng 1/0), hoặc dùng hai build directory có cấu hình local riêng. Không dùng khóa của board này cho board kia; không lấy `HIGH` từ CI làm polarity vận hành. Production ESP-NOW dùng kênh STA hiện tại; giữ cấu hình AP/kênh đã nghiệm thu cho cả hai board.

**PT100:** đặt rõ `WQ_PT100_WIRES` theo số dây thực tế và `WQ_PT100_RREF` theo reference đã đo. `esp32-slave-sensor-check` mặc định 3-wire, còn `slave-production` kế thừa mặc định code 2-wire/430 Ω nếu không override. Chạy sensor-check thành công không chuyển các giá trị đó sang production. Hướng dẫn này không chọn số dây hay RREF thay hồ sơ trạm.

**pH/TDS:** production đọc ADC trên slave GPIO1/GPIO2 rồi chuyển về master qua ESP-NOW; không đọc hai kênh này từ ADS1115 master. Giữ `WQ_ADC1_SCALE`, `WQ_ADC2_SCALE`, `WQ_PH_SLOPE`, `WQ_PH_OFFSET`, `WQ_TDS_FACTOR` đã hiệu chuẩn end-to-end. Giá trị thiếu/không hợp lệ được báo invalid/null. Không suy độ mặn từ TDS.

**Camera và ánh sáng:** profile mặc định là MJPEG 160×120, 20 FPS; giữ profile đã chấp nhận cho camera thực tế. OUT8/GPIO38 được đặt tên `light`, nhưng production đưa output về inactive và không bật OUT8 khi chụp. `batch optical` xác nhận vị trí/quang học, không bật đèn. Dùng nguồn sáng ổn định điều khiển độc lập như cấu hình đã nghiệm thu. Nếu hệ đèn chỉ sáng khi OUT8 active, cấu hình đó chưa khớp đường capture production hiện tại; cần giải quyết cách cấp sáng trước khi demo. `light on` thuộc image commissioning, không phải thao tác production.

## 3. Chuẩn bị và chạy một mẻ trên Web

**Sơ đồ EITEK phiên bản 3.** Để trống Y1 (GPIO20) vì rơ-le có thể đóng thoáng qua khi khởi động. Y2 (GPIO19) bơm nước mẫu thẳng vào cả ba ly một lần mỗi mẻ. Y6 (GPIO40) bơm nước cất hai lượt, mỗi lượt 10 mL/ly, tổng mục tiêu 60 mL. Kiểm tra nguồn, chân COM và đường xả khi Y3–Y6 cùng hoạt động. Lắp đủ ba ly và đo lại thể tích từng nhánh với cùng một xung trước khi chạy. Nếu các nhánh không cùng đạt thể tích yêu cầu, dừng để cân chỉnh đường nước.

Chỉ tiêu được chọn quyết định ly nào nhận thuốc thử. Các ly còn lại vẫn chứa nước mẫu đến bước xả đầu quy trình rửa. Kiểm tra Kiosk hỗ trợ rửa chung cả ba ly và chuỗi xác nhận bên dưới trước khi vận hành trên Web.

1. Chạy bộ FE/BE/Kiosk theo [runbook Web WF04](https://github.com/CrabSense/CrabSenseFE/blob/codex/wf04-ui-demo-20261207/docs/WF04_DEMO.md), với Kiosk có các thay đổi điều khiển Web và inspected reset của [PR #52](https://github.com/CrabSense/CrabSenseKiosk/pull/52). Kiosk phải gắn đúng khu, station và cặp hardware ID; bật supervised control, backend control và đồng bộ batch/media/NH3 evidence. Launcher Kiosk dùng `-Production -EnableWebControl -BackendStationId` với hồ sơ khởi động hiện có; thêm `-RequireScheduleApproval` nếu demo duyệt lượt theo lịch. Backend cần mở control gate của môi trường demo theo quy trình triển khai hiện có.
2. Vào **Phân tích nước**, chọn khu/trạm. Đợi đủ inventory và trạng thái mới của batch, cleaning, telemetry. Nếu Kiosk yêu cầu kiểm tra lúc khởi động, kiểm tra trạm rồi xác nhận recovery; **sau bước này** mới đợi gateway handshake và đọc trạng thái readiness. Không chờ handshake trước khi giải quyết yêu cầu kiểm tra ban đầu. Web readiness hiện yêu cầu cả bảy kênh dosing đã xác minh (`cal_mask=0x7f`), dirty mask bằng 0, storage hợp lệ và hai board idle. Nếu còn dirty, thực hiện bước rửa bên dưới; chỉ bắt đầu mẻ khi trạng thái là `ready`.
3. Nạp profile từ kết quả đo của trạm. Giữ vị trí `source` đầu tiên và điền `0` cho cả hai loại profile. Firmware bỏ qua giá trị cũ trong khoảng 0–10000 ms. Các chỉ tiêu cùng mẻ phải có cùng `sample` (Y2) và `total` (Y7). Đặt `drain` riêng cho từng ly, thời gian tính bằng ms. Lượng thuốc thử tính bằng µL, NO3 có ba loại, NO2 và NH3 có hai. Nạp đủ ba profile rửa dạng `clean profile ID 0 FILL_MS 60000 DRAIN_MS TOTAL_MS 2`. Dùng chung `FILL_MS` đã đo cho 10 mL mỗi nhánh và `TOTAL_MS` cho Y7. Đo lại cả khi mở van. Mỗi van có `DRAIN_MS` riêng. Tổng `FILL_MS + DRAIN_MS` của từng van không được vượt 10.000 ms. Nếu vượt, máy từ chối cấu hình. Nếu còn bẩn, hoàn tất rửa và xác minh trước mẻ mới.
4. Bắt đầu mẻ đã chọn; đo đủ ba chỉ tiêu thủ công dùng mask 7. Lượt định kỳ qua ô lịch đã đồng bộ của Kiosk. Với mẻ đủ ba, firmware chuẩn bị theo thứ tự NH3 → NO2 → NO3 và tự điều phối các thời gian phản ứng.
5. Làm thao tác thực tế rồi xác nhận đúng prompt: xác nhận ly sẵn sàng ở từng bước `route`, kiểm tra 5 mL trong ly đang xét trước khi thêm thuốc thử, trộn, thêm/lắc bột NO3, đặt camera/ánh sáng, xem ảnh. Chuẩn bị camera trước giờ phản ứng kết thúc. Bước ảnh chỉ xác nhận sau khi Web đã tải và kiểm đúng ảnh của mẻ/chỉ tiêu/capture hiện tại. Không xác nhận trước khi nhìn ảnh để chạy kịp hạn.
6. Theo dõi đến `BATCH COMPLETE`, chờ Backend nhận đủ evidence/ảnh rồi tiếp tục phân tích AI, đối chứng và công bố theo luồng Web. ACK của lệnh chỉ xác nhận yêu cầu được nhận/chấp nhận, không chứng minh thể tích đã bơm hay hoàn tất phép đo.
7. Khi mẻ hoàn tất, reset mẻ theo điều kiện UI, rửa cả ba ly bằng `clean start 7`. Xác nhận `clean route 1` một lần khi có yêu cầu. Máy xả lần lượt Y3 → Y4 → Y5 → Y7 trước khi rửa. Lượt đầu đóng các van, chạy Y6 rồi ngâm đủ 60 giây tính từ lúc Y6 tắt. Lượt hai mở Y3, Y4, Y5 cùng lúc với Y6. Khi Y6 tắt, giữ từng van mở thêm đúng thời gian xả đã đo. Chỉ khi cả ba van đóng mới chạy Y7 riêng. Sau khi xả tổng, kiểm tra thực tế từng ly và xác nhận theo từng yêu cầu `clean verify 1`, `clean verify 2`, `clean verify 3`. Đưa bộ rửa về idle. Nạp lại các profile cần dùng. Profile assay bị xóa bởi `batch reset`, profile rửa bị xóa bởi `clean reset`; reboot mất cả hai loại profile RAM. Dirty journal và hiệu chuẩn dosing NVS không được xóa để bỏ qua bước rửa.

## 4. Mốc thời gian cần theo dõi

Đây là các giới hạn hiện tại của firmware, không phải số để rút ngắn cho buổi demo. Nguồn: [BatchPlan](../firmware/shared/BatchPlan.h), [NO2](../firmware/shared/No2Recipe.h), [NO3](../firmware/shared/No3Recipe.h), [NH3](../firmware/shared/Nh3Recipe.h).

| Bước | Giới hạn và cách chuẩn bị |
| --- | --- |
| Chuẩn bị một assay trong batch | 90 giây từ khi nhận route: gồm bơm mẫu ở chỉ tiêu đầu tiên, dosing và các xác nhận trộn. Route prompt trước khi bắt đầu có hạn riêng 120 giây. |
| NO3 powder mix | Ít nhất 10 giây; thời gian này nằm trong ngân sách prep. |
| Phản ứng | NO2 300 giây, NO3 120 giây, NH3 600 giây từ xác nhận trộn cuối. Các timer có thể chồng nhau. |
| Optical/capture dispatch | Phải được firmware xử lý trước khi quá 10 giây từ hạn phản ứng; không tính lại từ lúc UI nhận prompt. Độ trễ mạng cũng dùng thời gian này. |
| Image | 60 giây từ khi vào bước ảnh, gồm khởi tạo camera, chụp, truyền/đồng bộ ảnh, tải/xem ảnh và xác nhận. Không phải 60 giây từ khi preview hiện ra. |

Firmware kiểm khoảng thời điểm chụp của mẫu mới trước khi bắt đầu chuẩn bị. Nếu khoảng đó có thể xung đột với ảnh đang chờ, máy đợi cửa sổ phù hợp hoặc chụp xong mẫu trước rồi mới cho pha mẫu tiếp theo. Xác nhận route cũ có thể bị từ chối khi cửa sổ đã đóng; không thêm mẫu hoặc thuốc thử trong trường hợp này. Timeout không tự thử lại, tự xả hoặc kéo dài timer phản ứng. Khi ảnh chưa tới hoặc không đạt, giữ nguyên bằng chứng lỗi và xử lý theo trạng thái thực tế.

## 5. STOP và phục hồi

| Tình huống | Hành vi và thao tác tiếp theo |
| --- | --- |
| STOP trên Web hoặc UART master (`stop`, `flow estop`) | Dừng output cục bộ, gửi STOP tới slave ở mức best effort; workflow đang chạy chuyển Fault để không tiếp tục sau khi disarm. UART được đọc trước poll và các nhánh batch/clean. Kiểm tra tại trạm; không xem log/ACK là xác nhận ngõ ra đã dừng vật lý. |
| UART slave `stop` / `flow estop` | Ưu tiên trước lệnh radio của vòng lặp; ngắt receipt, disarm, yêu cầu hủy camera, vô hiệu motion replay và chốt E-stop. Không thêm đường UART `flow clear`; Web recovery không xóa chốt này. Sau kiểm tra, dùng chính sách khởi động lại đã nghiệm thu để thiết lập lại cặp board/Kiosk; không tự rearm/replay. |
| `CLEAN FAULT` khi TLS còn hợp lệ | `batch status` vẫn trả lời khi cleaning active/fault. Đợi batch status, clean status và telemetry mới, ngõ ra idle, boot/sequence còn xác định. Nếu Kiosk cho phép, xác nhận đã kiểm tra và gửi `clean reset`; chờ ACK khớp và trạng thái idle rồi mới xác nhận recovery. Reset chỉ xóa state/profile rửa RAM, giữ dirty mask; nạp lại profile và rửa/xác minh trước assay mới. |
| TLS đã kết nối rồi bị ngắt | Firmware chốt inspection và chỉ cho phép truy vấn giới hạn. Kiosk đóng cả hai kết nối. Sau kiểm tra thiết bị, **khởi động lại hai board và Kiosk** theo quy trình hiện có; đợi inventory/status mới, xác nhận recovery rồi đợi gateway handshake và đọc readiness. Nạp lại profile và xử lý dirty mask trước mẻ mới. Bấm recovery trên Web không tự mở chốt transport trong firmware. |
| Boot/sequence không chắc, lệnh không rõ kết quả | Xem trạng thái và nhật ký, thực hiện kiểm tra tại trạm. Không gửi lại lệnh vật lý theo phỏng đoán. Nếu không đủ điều kiện reset/recovery, giữ trạng thái khóa cho đến khi quy trình phục hồi hoàn tất. |

Khi cần dừng tức thời độc lập với phần mềm/đường truyền, dùng phương tiện dừng vật lý đã nghiệm thu. Các lệnh trên không tạo phản hồi đo trực tiếp trạng thái điện của tải.

## Tài liệu đối chiếu

- [Cấu hình build](../platformio.ini), [pin và interlock output](../firmware/shared/Hardware.h), [pin map](../firmware/shared/PortMap.h).
- [Batch](v2-batch.md), [rửa và dirty journal](v2-clean.md), [hiệu chuẩn dosing](v2-dosing-calibration.md), [gateway ACK](v2-gateway.md).
- [Kiosk TLS và restart boundary](https://github.com/CrabSense/CrabSenseKiosk/blob/main/docs/water-bench-wifi.md).

CI/host tests kiểm cấu hình, giao thức và state machine; chúng không thay bằng chứng nghiệm thu của thiết bị. Không dùng dữ liệu mô phỏng hoặc fixture làm kết quả đo thật.
