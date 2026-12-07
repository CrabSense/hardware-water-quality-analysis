# WF04 — tính liều thuốc, thời gian bơm và mồi ống

Thông số chủ dự án cung cấp ngày 07/12/2026: bơm dosing **50 mL/phút**, ống silicone ghi **2,5–3 mm**; hai bơm nguồn/mẫu **1,5–2 L/phút**, ống ghi **8 mm**. Chưa có chiều dài ống, xác nhận đường kính trong, thể tích giọt của từng chai hoặc bảng đo lưu lượng tại đầu ra. Các thông số này dùng để tính ước lượng, không tạo hồ sơ hiệu chuẩn.

## Các phép tính đã tích hợp

Với thể tích `V` tính bằng µL và lưu lượng `Q` tính bằng mL/phút:

```text
thời gian (ms) = 60 × V (µL) / Q (mL/phút)
thể tích liều (µL) = số giọt × thể tích mỗi giọt (µL)
```

| Đầu vào | Thể tích | Thời gian ước tính |
| --- | --- | --- |
| Dosing 50 mL/phút; giả định 50 µL/giọt; 5 giọt | 250 µL | 300 ms |
| Dosing 50 mL/phút; giả định 50 µL/giọt; 7 giọt | 350 µL | 420 ms |
| Mẫu 5 mL; bơm 1,5 L/phút | 5.000 µL | 200 ms |
| Mẫu 5 mL; bơm 2 L/phút | 5.000 µL | 150 ms |

**50 µL/giọt là giả định hiển thị, chưa phải số đo của bộ test.** Từng chai có liều tương đương 5/7 giọt đo riêng. Phần thuốc vẫn truyền bằng µL và chạy qua hiệu chuẩn đã xác minh trên slave; bộ tính không thay phép nội suy hiệu chuẩn và không đếm giọt bằng cảm biến.

Khoảng 150–200 ms là kết quả cho 5 mL khi lưu lượng thực tại đầu ra không đổi. `sourceMs` và `sampleMs` là hai trường riêng: bơm nguồn còn tùy lượng nước cần cấp cho hệ thống, không tự nhận mục tiêu 5 mL. Không lấy trung bình khoảng lưu lượng làm số đã đo. Lệnh bảo trì `outpulse` hiện có giới hạn tối thiểu 250 ms; bộ tính không thay giới hạn này hoặc tạo lệnh chạy xung 150–200 ms. Thể tích mẫu vẫn phải được kiểm tra ở bước `confirm_sample`.

## Mồi ống được tính riêng

Nhập **đường kính trong** và chiều dài thực của đoạn ống cần lấp đầy. Với đường kính `d` tính bằng mm và chiều dài `L` tính bằng cm:

```text
thể tích ống (µL) = π × d² × (10 × L) / 4
thời gian lấp đầy lý thuyết (ms) = 60 × thể tích ống (µL) / Q (mL/phút)
```

Thời gian làm tròn tới ms gần nhất từ thể tích hình học chưa làm tròn. Ví dụ tại 50 mL/phút:

| Đường kính trong | Chiều dài | Thể tích hình học | Thời gian ước tính |
| --- | --- | --- | --- |
| 2,5 mm | 5 cm | khoảng 245,437 µL | 295 ms |
| 2,5 mm | 50 cm | khoảng 2.454,369 µL | 2.945 ms |
| 3 mm | 100 cm | khoảng 7.068,583 µL | 8.482 ms |

Đây là phần ống đã nhập, chưa bao gồm khoang bơm hoặc đầu nối ngoài phần đó. Không tự coi kích thước ngoài của ống là đường kính trong. Để trống kích thước chưa biết thì bộ tính yêu cầu nhập, không đoán một thời gian mồi.

Mồi trước khi hiệu chuẩn và trước lần cấp thuốc khi đường ống đang rỗng hoặc có khí. Hứng lượng thuốc mồi riêng; kiểm tra thuốc thật đã tới đầu ra và trạng thái đường ống sau khi dừng. Sau khi ống đầy, các liều tiếp theo đẩy thuốc đã có sẵn trong ống ra. **Không cộng thể tích mồi vào mỗi liều thuốc của mẫu.** Trạng thái ống đầy được xác nhận tại trạm, không suy từ ACK hoặc việc hết thời gian chạy.

## Dùng trên Web

Trong **Phân tích nước → Vận hành WaterBench → Rửa lọ, thông số và bảo trì**, mở bộ tính thời gian bơm. Có thể đổi lưu lượng và µL/giọt theo phép đo của từng chai, xem liều 5/7 giọt, thời gian lấy mẫu và lượng mồi ống riêng.

Bộ tính không gửi lệnh tới trạm, không điền các ô profile, không thay trạng thái hiệu chuẩn và không lưu calibration vào NVS. Sau khi đo/kiểm chứng tại đầu ra, nhập các giá trị của trạm vào form profile hiện có. Hiệu chuẩn dosing vẫn theo [quy trình đo hai điểm và kiểm tra độc lập](v2-dosing-calibration.md).

## Dùng qua UART bảo trì master

Các lệnh sau **chỉ tính và in kết quả** trên target production, khi không có workflow giữ quyền và hai bộ điều khiển không armed/đang chạy:

```text
estimate
estimate dose 50 50 5
estimate dose 50 50 7
estimate prime 2500 500
```

- `estimate`: in các ví dụ theo thông số danh nghĩa ở bảng đầu.
- `estimate dose FLOW_ML_MIN DROP_UL DROPS`: tính một liều từ ba số nguyên dương do người vận hành nhập. Ví dụ trên vẫn dùng giả định 50 µL/giọt.
- `estimate prime INNER_DIAMETER_UM LENGTH_MM`: đường kính **trong** bằng µm, chiều dài bằng mm; lưu lượng danh nghĩa 50 mL/phút. `2500 500` tương ứng 2,5 mm và 50 cm.

Kết quả vượt khoảng vận hành chỉ được báo, không bị cắt xuống hoặc chia thành nhiều xung. Dữ liệu thiếu, sai cú pháp hoặc vượt miền tính toán bị từ chối. Các lệnh estimate không bật output, không gửi ARM/STOP/PRIME, không ghi dirty journal, profile hoặc calibration. Không cần kết nối slave để làm phép tính tại bàn khi trạng thái quan sát đang idle.

Lệnh vật lý `prime CH MS` đã có là thao tác khác: chạy bơm ở kênh đã chọn khi đủ các điều kiện bảo trì. Chỉ dùng theo quy trình mồi đã kiểm tra của trạm; không tự chạy từ bộ tính và không tự thêm vào recipe.

## Kiểm chứng phần mềm

Host tests kiểm phép đổi đơn vị, ví dụ liều/ống, giới hạn và việc lệnh estimate không điều khiển output hoặc sửa trạng thái. Test giao diện kiểm việc thay đầu vào cập nhật kết quả nhưng không gửi command hoặc điền profile. Các tests này không đo lượng thuốc, thời gian đóng relay, bọt khí hay giọt tại đầu ống thật.
