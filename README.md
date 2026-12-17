# Hydroponic STEM - Trợ lý chăm cây thông minh

Dự án gồm 2 bo mạch làm việc cùng nhau:

| Bo mạch | Thư mục code | Nhiệm vụ |
|---|---|---|
| **Arduino Uno** | `plant_node` | Đọc cảm biến (độ ẩm đất, bể nước, pH, độ đục, mưa) và bật/tắt máy bơm |
| **UNIHIKER K10** | `plant_k10` | Màn hình, giọng nói, gửi báo cáo qua Telegram, hỏi đáp AI |

Thư mục `sensor_check` là chương trình nhỏ để thử xem các cảm biến có hoạt động không.

---

# Hướng dẫn cho người chưa từng lập trình

Bạn không cần biết lập trình.
Chỉ cần làm đúng từng bước dưới đây, theo thứ tự.
Lần đầu làm sẽ mất khoảng 30-45 phút.

## Bước 0: Chuẩn bị

- Một máy tính Windows hoặc macOS có kết nối Internet.
- Bo **Arduino Uno** và bo **UNIHIKER K10**.
- Cáp USB cho từng bo: Uno dùng cáp USB-B (đầu vuông, giống cáp máy in), K10 dùng cáp USB-C.

> **Quan trọng:** Cáp phải là cáp **truyền dữ liệu**.
> Nhiều cáp sạc điện thoại rẻ tiền chỉ có dây sạc, máy tính sẽ không nhận ra bo mạch.
> Nếu làm theo hướng dẫn mà máy không thấy bo, hãy thử đổi cáp khác trước tiên.

## Bước 1: Tải code về máy

1. Mở trình duyệt, vào địa chỉ: https://github.com/hiinguyen/hydroponic-stem
2. Bấm nút màu xanh lá **`<> Code`** ở gần đầu trang.
3. Bấm **Download ZIP**.
   Máy sẽ tải về file `hydroponic-stem-main.zip`.
4. Giải nén file ZIP:
   - **Windows:** chuột phải vào file, chọn **Extract All...** (Giải nén tất cả), rồi bấm **Extract**.
   - **macOS:** bấm đúp vào file ZIP.
5. Bạn sẽ có thư mục `hydroponic-stem-main`.
   Hãy chuyển thư mục này vào **Documents** (Tài liệu) để dễ tìm.

Bên trong thư mục phải thấy các thư mục con: `libraries`, `plant_k10`, `plant_node`, `sensor_check`.
Nếu bạn thấy thêm một lớp thư mục `hydroponic-stem-main` lồng bên trong, hãy dùng thư mục **bên trong** đó cho các bước sau.

## Bước 2: Cài phần mềm Arduino IDE

Arduino IDE là phần mềm miễn phí dùng để nạp code vào bo mạch.

1. Vào https://www.arduino.cc/en/software
2. Tải bản **Arduino IDE 2** phù hợp với máy của bạn (Windows hoặc macOS).
   Nếu trang hỏi quyên góp, bấm **Just Download** để tải miễn phí.
3. Mở file vừa tải và cài đặt như phần mềm bình thường, cứ bấm **Next / Agree / Install**.
   Nếu Windows hỏi có cài **driver** (trình điều khiển) không, hãy chọn **Install / Có**.
4. Mở Arduino IDE lên.
   Lần đầu mở có thể mất 1-2 phút để nó tự cài thêm thành phần, cứ đợi.

## Bước 3: Chỉ cho Arduino IDE biết thư mục dự án

Bước này giúp Arduino IDE tìm thấy các thư viện đi kèm dự án (nằm trong thư mục `libraries`).

1. Trong Arduino IDE, mở **File > Preferences...**
   (trên macOS là **Arduino IDE > Settings...**).
2. Ở dòng **Sketchbook location**, bấm **Browse** và chọn thư mục `hydroponic-stem-main` ở Bước 1.
3. **Chưa đóng cửa sổ này**, làm tiếp Bước 4.

## Bước 4: Cài gói hỗ trợ bo UNIHIKER K10

Arduino IDE mặc định chưa biết bo K10, cần cài thêm.

1. Vẫn trong cửa sổ Preferences, tìm ô **Additional boards manager URLs**.
2. Dán đúng dòng sau vào ô đó:

   ```
   https://downloadcd.dfrobot.com.cn/UNIHIKER/package_unihiker_index.json
   ```

3. Bấm **OK**.
4. **Đóng hẳn Arduino IDE rồi mở lại** để nó nhận thư mục dự án mới.
5. Ở thanh bên trái, bấm biểu tượng **Boards Manager** (hình bo mạch, thứ 2 từ trên xuống).
6. Gõ `unihiker` vào ô tìm kiếm.
7. Ở mục **UNIHIKER** (by DFRobot), bấm **INSTALL**.
   Gói này khá nặng, có thể mất 5-15 phút tùy mạng.
   Đợi đến khi chữ INSTALL đổi thành **INSTALLED**.
8. Cũng trong Boards Manager, gõ `Arduino AVR`.
   Nếu mục **Arduino AVR Boards** chưa có chữ INSTALLED thì bấm **INSTALL** (cần cho bo Uno).

## Bước 5: Tạo file cấu hình `config.h` (bắt buộc cho K10)

Bo K10 cần một file tên `config.h` chứa tên WiFi, mật khẩu và các khóa bí mật.
Để bảo mật, file này **không có sẵn** trên GitHub, bạn phải tự tạo từ file mẫu.

1. Mở thư mục `hydroponic-stem-main/plant_k10` bằng File Explorer (Windows) hoặc Finder (macOS).
2. Tìm file `config.example.h`.
3. Sao chép file đó (Ctrl+C rồi Ctrl+V, trên macOS là Cmd+C rồi Cmd+V).
4. Đổi tên bản sao thành đúng **`config.h`**.

> **Lỗi rất hay gặp trên Windows:** Windows hay ẩn phần đuôi file, khiến file bị đặt nhầm thành `config.h.txt`.
> Để chắc chắn, trong File Explorer bấm **View (Xem)** và bật **File name extensions (Phần mở rộng tên tệp)**, rồi kiểm tra lại tên file.

5. Trong Arduino IDE, chọn **File > Open...** và mở file `plant_k10/plant_k10.ino`.
   Arduino IDE sẽ hiện nhiều tab ở phía trên, bấm vào tab **`config.h`**.
6. Điền thông tin vào giữa hai dấu ngoặc kép `""`:

   | Dòng | Điền gì | Bắt buộc? |
   |---|---|---|
   | `WIFI_SSID` | Tên WiFi nhà bạn (phải là WiFi **2.4 GHz**, K10 không bắt được 5 GHz) | Nên có |
   | `WIFI_PASSWORD` | Mật khẩu WiFi | Nên có |
   | `TELEGRAM_BOT_TOKEN`, `TELEGRAM_CHAT_ID` | Để cây nhắn tin cho bạn qua Telegram | Không |
   | `OPENCODE_API_KEY` | Để hỏi đáp với AI | Không |
   | `WEATHER_LATITUDE`, `WEATHER_LONGITUDE`, `WEATHER_PLACE` | Vị trí đặt cây, để xem thời tiết | Không |

   Ví dụ: `#define WIFI_SSID "NhaMinh_2G"`.
   Dòng nào chưa có thông tin thì cứ để trống `""`, màn hình và cảm biến vẫn chạy bình thường.
   Lấy tọa độ bằng Google Maps: chuột phải vào vị trí nhà bạn, bấm vào dòng số đầu tiên để sao chép (số trước dấu phẩy là latitude, số sau là longitude).

7. Bấm **Ctrl+S** (macOS: **Cmd+S**) để lưu.

> **Không bao giờ** gửi file `config.h` cho người khác hay đăng lên mạng, vì nó chứa mật khẩu của bạn.

## Bước 6: Nạp code vào Arduino Uno

1. Cắm Arduino Uno vào máy tính bằng cáp USB.
   Đèn trên bo sẽ sáng.
2. Trong Arduino IDE, chọn **File > Open...** và mở file `plant_node/plant_node.ino`.
3. Bấm vào ô chọn bo mạch trên thanh công cụ (ngay cạnh các nút tròn ở góc trên bên trái), chọn **Select other board and port...**:
   - Ở cột **BOARDS**, gõ `uno` và chọn **Arduino Uno**.
   - Ở cột **PORTS**, chọn cổng vừa xuất hiện (Windows: dạng `COM3`, `COM4`... macOS: dạng `/dev/cu.usbmodem...`).
   - Bấm **OK**.

   > Không biết chọn cổng nào? Rút cáp ra, xem danh sách, rồi cắm lại.
   > Cổng **mới xuất hiện** chính là bo của bạn.

4. Bấm nút **Upload** (hình mũi tên chỉ sang phải, ở góc trên bên trái).
5. Đợi khoảng 30 giây.
   Khi khung phía dưới hiện chữ **Done uploading** là thành công.

## Bước 7: Nạp code vào UNIHIKER K10

1. Cắm K10 vào máy tính bằng cáp USB-C.
2. Trong Arduino IDE, mở file `plant_k10/plant_k10.ino` (nếu đã mở ở Bước 5 thì chuyển sang cửa sổ đó).
3. Bấm ô chọn bo mạch, chọn **Select other board and port...**:
   - Ở cột **BOARDS**, gõ `k10` và chọn **unihiker k10**.
   - Ở cột **PORTS**, chọn cổng của K10 (dùng mẹo rút ra cắm lại như trên).
   - Bấm **OK**.
4. Bấm nút **Upload** (mũi tên sang phải).
5. Lần nạp này **lâu hơn nhiều**, khoảng 2-5 phút, vì chương trình lớn.
   Khung phía dưới sẽ chạy phần trăm, cứ đợi.
   Khi hiện **Done uploading** hoặc `Hard resetting via RTS pin...` là xong.
6. Màn hình K10 sẽ khởi động lại và hiện bảng theo dõi cây.

> Mỗi lần sửa `config.h` (ví dụ đổi WiFi), bạn phải làm lại Bước 7 để K10 nhận thông tin mới.

## Bước 8: Nối dây hai bo với nhau

K10 nói chuyện với Uno qua 3 sợi dây (chuẩn I2C).
Bên K10, dùng cổng **I2C** (cổng cắm 4 chân có in chữ I2C):

| Arduino Uno | UNIHIKER K10 (cổng I2C) |
|---|---|
| `A4` (SDA) | `SDA` (thường là dây xanh lá) |
| `A5` (SCL) | `SCL` (thường là dây xanh dương) |
| `GND` | `GND` (dây đen) |

**Rút điện cả hai bo trước khi cắm hoặc rút dây.**
Nếu nối dây chưa đúng, màn hình K10 vẫn chạy nhưng báo mất kết nối với bo cảm biến.

Cảm biến cắm vào Uno như sau:

| Cảm biến | Chân trên Uno |
|---|---|
| Cảm biến mưa | `D2` |
| Cảm biến mực nước bể | `D3` |
| Relay máy bơm | `D4` |
| Cảm biến pH | `A0` |
| Cảm biến độ đục | `A1` |
| Cảm biến độ ẩm đất | `A3` |

## (Không bắt buộc) Kiểm tra cảm biến

Nếu nghi ngờ một cảm biến bị hỏng hoặc cắm sai chân:

1. Làm như Bước 6 nhưng mở file `sensor_check/sensor_check.ino` và nạp vào Uno.
2. Bấm biểu tượng **kính lúp** ở góc trên bên phải (Serial Monitor).
3. Ở góc phải của khung Serial Monitor, chọn tốc độ **9600 baud**.
4. Bạn sẽ thấy giá trị từng cảm biến hiện ra liên tục.
   Thử nhúng cảm biến độ ẩm đất vào nước, giá trị phải thay đổi.
5. Kiểm tra xong, **nhớ nạp lại `plant_node`** (Bước 6) để Uno quay về chương trình chính.

## Gặp lỗi thì làm gì?

| Hiện tượng | Cách xử lý |
|---|---|
| Không thấy cổng nào trong danh sách PORTS | Đổi cáp USB khác (cáp phải truyền dữ liệu). Thử cổng USB khác trên máy tính. Với Uno loại "bản sao" giá rẻ, cài driver **CH340** (tìm Google "CH340 driver"). |
| `config.h: No such file or directory` | Chưa làm Bước 5, hoặc file bị đặt nhầm tên thành `config.h.txt`. |
| `PlantProtocol.h: No such file or directory` hoặc `ArduinoJson.h: No such file or directory` | Bước 3 chưa đúng thư mục. Sketchbook location phải là thư mục chứa trực tiếp `libraries`, `plant_k10`, `plant_node`. Đặt lại rồi đóng mở lại Arduino IDE. |
| `unihiker_k10.h: No such file or directory` | Chưa chọn đúng bo **unihiker k10** (Bước 7), hoặc chưa cài gói UNIHIKER (Bước 4). |
| Nạp K10 báo `Failed to connect` | Rút cáp K10 ra cắm lại, chọn lại cổng rồi bấm Upload lần nữa. |
| Nạp Uno báo `avrdude: ... not in sync` | Kiểm tra đã chọn **Arduino Uno** và đúng cổng. Rút dây đang cắm ở chân `D0`/`D1` (nếu có) rồi thử lại. |
| K10 không lên mạng | WiFi phải là 2.4 GHz. Kiểm tra tên và mật khẩu trong `config.h` (phân biệt chữ hoa và chữ thường), rồi làm lại Bước 7. |

Khi nhờ người khác giúp, hãy chụp màn hình **toàn bộ** dòng chữ màu cam/đỏ ở khung dưới cùng của Arduino IDE, sẽ dễ tìm lỗi hơn nhiều.

## Cập nhật khi có code mới

1. Sao chép file `plant_k10/config.h` của bạn ra chỗ khác (ví dụ Desktop) để giữ lại.
2. Tải ZIP mới như Bước 1, giải nén và thay cho thư mục cũ.
3. Chép `config.h` trở lại vào thư mục `plant_k10`.
4. Nạp lại cả hai bo theo Bước 6 và Bước 7.

---

## Dành cho người dùng nâng cao (Linux, dòng lệnh)

Script `flash.sh` biên dịch và nạp bằng `arduino-cli`:

```bash
./flash.sh uno       # nạp Arduino Uno
./flash.sh k10       # nạp UNIHIKER K10
./flash.sh all       # nạp cả hai (khi sửa libraries/PlantProtocol)
./flash.sh test      # chạy unit test trên máy tính
./flash.sh ports     # liệt kê bo đang cắm
```

Lưu ý: `UNO_PORT` và `K10_PORT` trong `flash.sh` đang trỏ tới số serial của bo của tác giả.
Hãy sửa lại theo kết quả `./flash.sh ports` trên máy bạn.
Trên Linux, gói UNIHIKER 0.0.5 cần thêm file `platform.local.txt` để gọi đúng `esptool` (script sẽ báo nếu thiếu).
