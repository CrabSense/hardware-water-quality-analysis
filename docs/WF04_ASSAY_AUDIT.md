# WF04 — kết quả kiểm tra trình tự phân tích nước

Đối chiếu ngày 07/12/2026 giữa code và ảnh bộ test do chủ dự án cung cấp. Các ảnh bổ sung đã giải quyết mâu thuẫn với phần mô tả 3–5 phút ban đầu: **NO2 chờ 5 phút, NO3 chờ 2 phút sau bước bột, NH3/NH4 chờ khoảng 10 phút**. Các timer firmware hiện có được giữ nguyên.

## 1. Trình tự đã đối chiếu

| Chỉ tiêu | Hướng dẫn được cung cấp | Firmware |
| --- | --- | --- |
| NO2 Sera 04410 | Tráng, 5 mL; lắc thuốc; 5 giọt số 1 và trộn; 5 giọt số 2 và trộn; chờ 5 phút. | CH1 → xác nhận trộn → CH2 → xác nhận trộn → 300 giây → chụp. Khớp thứ tự và thời gian. |
| NO3 VASTOCEAN | Tráng hai lần, 5 mL; 7 giọt số 1 và trộn; 7 giọt số 2 và trộn; **1/3 muỗng bột, lắc 10 giây**; 7 giọt số 3 và trộn; chờ 2 phút; nhìn ngang với nền trắng. | CH3 → trộn → CH4 → trộn → thêm bột thủ công → chờ xác nhận lắc ít nhất 10 giây → CH5 → trộn → 120 giây → chụp. Khớp. |
| NH3/NH4 | 5 mL; 5 giọt I và trộn; 5 giọt II và trộn; sau khoảng 10 phút so màu, nhìn ngang. | CH6 → trộn → CH7 → trộn → 600 giây → chụp. Khớp. |

NO3: [ảnh hướng dẫn trên trang SeaSun được chủ dự án dẫn](https://seasunaquarium.com/shop/images/stories/product_link/vastocean%20no3%20test%2001.jpg) và ảnh gửi bổ sung cùng nội dung. Ảnh này có watermark nhà bán hàng; chưa chứng minh revision/lô kit. NH3: đọc trực tiếp mặt hộp gửi bổ sung, dòng “Sau khoảng 10 phút”, không suy thời gian từ bảng màu. NO2: ảnh bổ sung ghi “BỘ TEST NO2 SERA 04410”, phù hợp [hướng dẫn Sera](https://www.sera.de/en/service/faq/faq-detail/using-the-sera-nitrite-test/).

Nguồn code: [No2Recipe.h](../firmware/shared/No2Recipe.h), [No3Recipe.h](../firmware/shared/No3Recipe.h), [Nh3Recipe.h](../firmware/shared/Nh3Recipe.h), [mapping/dispatch master](../firmware/eitek-master/main.cpp).

## 2. Phần máy điều khiển và phần người vận hành làm

1. Người vận hành tráng lọ bằng mẫu trước khi start. Không có state tự tráng bằng nước mẫu trong recipe assay; chu trình rửa riêng dùng nước rửa không tự thay bước này.
2. Y2 bơm mẫu đồng thời cho ba ly một lần ở đầu mẻ theo thời gian đã đo. Y1 để trống, Y6 chỉ dùng cho nước cất khi rửa. Người vận hành kiểm tra đúng 5 mL tại `confirm_sample`. Hằng số 5000 µL không phải cảm biến đo thể tích.
3. Các CH1–CH7 bơm theo µL đã hiệu chuẩn; cần lượng tương đương 5 hoặc 7 giọt đã đo riêng cho từng thuốc. Firmware không đếm giọt và không mặc định µL/giọt.
4. Người vận hành trộn sau từng thuốc; thêm/lắc bột NO3 bằng tay. Code không có motor trộn hoặc cấp bột. Guard 10 giây xác nhận thời gian đã trôi qua, không đo thao tác lắc thật.
5. Timer phản ứng bắt đầu khi xác nhận trộn cuối. Xác nhận ngay sau khi làm xong để không dịch mốc thời gian.
6. Người vận hành xác nhận đúng ly cần chuẩn bị, bố trí camera và ánh sáng theo hướng dẫn. Camera chụp sau hạn phản ứng, qua khởi tạo USB và warmup ít nhất 3 giây/40 frame; không chứng minh phơi sáng đúng giây 120/300/600.
7. Chỉ xả khi tất cả ảnh của các chỉ tiêu đã chọn được xác nhận: OUT3/4/5 lần lượt, OUT7 một lần cuối. Sau đó rửa và kiểm tra để xóa dirty theo quy trình hiện có.

## 3. Các sửa lỗi phần mềm trong lượt kiểm tra

- `batch status` vẫn trả khi cleaning đang chạy hoặc Fault, để Kiosk lấy đủ trạng thái mới cho inspected reset.
- UART `stop`/`flow estop` được xử lý trong đường production; workflow chuyển Fault, slave chốt E-stop và không nhận tiếp chuyển động trong vòng lặp đó.
- Admission của batch xét cả khoảng chuẩn bị 0–90 giây trước khi lấy mẫu/thêm thuốc, giữ khoảng cách hạn chụp 70 giây. Xác nhận route muộn bị chặn trước `recipe.start`, thay vì pha xong rồi mới phát hiện xung đột. Guard cuối vẫn giữ; không kéo dài phản ứng để né xung đột.
- Khi cửa sổ route đóng, firmware báo `route_pending=0`; Kiosk thu hồi nút xác nhận trên Web. ACK từ chối đến muộn không làm nút cũ xuất hiện lại. Cửa sổ mới có mã prompt mới, nên lệnh gắn với cửa sổ cũ bị chặn.
- Bản tham chiếu NH4 phía AI được sửa thành mức màu 0; 0,5; 1; 3; 5 và hàng 0,5; 1; 3; 5. Ô (3; pH 8,5) giữ chữ in 0,03 nhưng không trả lookup số vì còn mâu thuẫn. Backend pin revision mới; lịch sử cũ không được viết lại.

## 4. Bảng màu không thay hiệu chuẩn

Thẻ NO2 riêng có mức 0,25 mg/L và không thấy hãng; giữ reference riêng, không gộp vào chart Sera khác revision. Thẻ NO3 có hai dãy nước biển/nước ngọt, lưu nguyên nhãn: 0/6/12,5/25/50 và 0/12,5/25/50/100; không áp dụng phép nhân đôi chung. Thẻ NH4 ghi đầu vào NH4+ và bảng đầu ra NH3; tên workflow `NH3` không tự chứng minh đại lượng đã đo là NH3 tự do.

AI fit từ ảnh chuẩn và mẫu kiểm chứng độc lập theo điều kiện đo đã ghi trong calibration. Ảnh thẻ màu điện thoại/sản phẩm chỉ là tài liệu đối chiếu. Kết quả host tests và CI kiểm được phần mềm; lượt này không nạp firmware hoặc thực hiện mẻ nước thật.

## 5. Dấu vết ảnh hướng dẫn

| Ảnh chủ dự án cung cấp | SHA-256 |
| --- | --- |
| NO2 Sera 04410 | `7604f1a4547ed6ca94040d9164bbc145fcf3afe2de0495ab16e90ab4676e17ed` |
| NO3 quy trình có bột | `0fc0ca5b54f75aa423708f1103e9f8787b4652844729d3fb67a1cc854913453a` |
| NH3/NH4 mặt hộp 10 phút | `1a8dafd7ee7db9b3de376f433c00c86718b323ecad708fe42bb0c3619f7d947e` |
| NH4/pH bảng màu | `f3a2a77371f6b98fcc100b2074ae36e86d78e2d1b3821770c107cd1b1339a36f` |
