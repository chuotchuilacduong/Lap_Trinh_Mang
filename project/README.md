# Mô phỏng điều khiển hệ thống chăm sóc vườn cây tự động

Các chương trình C dùng socket POSIX, chạy trên Linux hoặc WSL:

- **`garden_sim`**: mô phỏng một hoặc nhiều vườn. Mỗi vườn có mảnh đất riêng (độ ẩm, N, P, K) và các thiết bị: cảm biến, bơm tưới, bón phân NPK, đèn quang hợp. Mỗi thiết bị có ID, mật khẩu và cổng TCP riêng.
- **`controller`**: ứng dụng điều khiển dạng menu. Mỗi bản cài có App ID ngẫu nhiên, dùng để quản lý vườn, quét, kết nối và điều khiển thiết bị.
- **`controller_gui`**: ứng dụng điều khiển có giao diện đồ họa (GTK 3), cùng chức năng, giao thức và dữ liệu với `controller`.

### Bảo vệ dữ liệu khi chạy nhiều controller

Danh sách vườn được ghi vào file tạm cùng thư mục, đồng bộ ra đĩa rồi đổi tên
nguyên tử; lỗi ghi không làm mất file cũ. File mới chỉ cho chủ sở hữu đọc/ghi.
Controller dùng khóa `<gardens.txt>.lock` và kiểm tra phiên bản đã đọc để từ chối
ghi đè thay đổi của controller khác. Khi gặp thông báo dữ liệu đã thay đổi,
ghi lại chỉnh sửa chưa lưu, khởi động lại controller rồi áp dụng lại.
Nên dùng thư mục `-d` riêng cho mỗi ứng dụng; cơ chế này không tự hợp nhất dữ liệu.
Khóa bảo vệ các controller cùng dùng cơ chế này trên hệ thống file cục bộ Linux.

### Tiếp tục phiên mô phỏng

`garden_sim` tạo `state/<ID nhỏ nhất trong cấu hình>.session` khi chưa có file. File
giữ đồng hồ, đất của từng vườn, số đo gần nhất, lượng nước và phân đã dùng, điện
năng và thời gian bật đèn thủ công. Simulator ghi bản mới khoảng mỗi 5 giây
và khi thoát bằng Ctrl+C hoặc SIGTERM. Nếu tiến trình bị dừng đột ngột, lần
chạy sau tiếp tục từ bản ghi gần nhất. Thời gian tắt không làm đồng hồ mô
phỏng tiến lên.

`state/<ID>.state` giữ cấu hình, mật khẩu, trạng thái bật/tắt và token của
thiết bị. Simulator lưu các thay đổi này trước khi xác nhận thành công, nên
controller có thể dùng lại token sau khi khởi động. Đổi mật khẩu vẫn hủy
token của các App ID khác. Mỗi simulator giữ khóa trên ID thiết bị suốt
phiên chạy để chỉ một tiến trình được ghi trạng thái của ID đó trong cùng
thư mục `state/`.

Chạy lại trong cùng thư mục với cùng tập ID và loại thiết bị để phục hồi
phiên. File phiên của bản cũ (một mảnh đất chung) vẫn đọc được. Nếu chỉ có một
vườn thì đổi tên vườn vẫn giữ phiên. Thay đổi tập thiết bị hoặc tập vườn bắt đầu phép mô phỏng mới, thiết lập của các
thiết bị đã có vẫn được đọc từ file `.state`.

## Chạy

```bash
make
./bin/garden_sim config/garden1.conf   # -s <phút mô phỏng/giây> (mặc định 10), -p <cổng quét>
./bin/controller                       # -b <địa chỉ broadcast>, -p <cổng quét>, -d <thư mục dữ liệu>
```

- **Khai báo vườn** trong file cấu hình bằng dòng `garden <tên>`, tên không dấu cách. Các thiết bị phía dưới thuộc vườn đó và dùng chung một mảnh đất. `config/two_gardens.conf` là ví dụ một server có hai vườn.
- **Tên vườn hiện cho mọi người khi quét.** Client dùng luôn tên này khi thêm thiết bị, hoặc chọn vườn khác.
- **Nhiều máy chạy server cùng mạng:** đặt ID thiết bị khác nhau trên mỗi máy, vì client nhận ra thiết bị đã lưu qua ID.
- **Mật khẩu thiết bị:** vườn 1 là `123456`, vườn 2 là `abcdef`.
- **Muốn có app thứ hai** (App ID khác): chạy `./bin/controller -d data2`.
- **Dữ liệu sinh ra khi chạy** (xoá bằng `make reset-data`):
  - `state/<ID>.state`: thông số và mật khẩu của thiết bị.
  - `state/<ID>.session`: bản ghi phiên mô phỏng để tiếp tục sau khi khởi động lại.
  - `logs/<ID>.log`: log hoạt động của thiết bị.
  - `data/`: App ID, danh sách vườn và token.
- **Khi chạy trên 2 máy** mà không quét thấy thiết bị (broadcast thường không qua được WSL2), dùng `-b <IP máy chạy garden_sim>`.

### Giao diện đồ họa

```bash
sudo apt install libgtk-3-dev pkg-config   # chỉ cần cài một lần
make gui
./bin/controller_gui                       # cùng tùy chọn -b, -p, -d như controller
```

`make` không build phần này, nên `garden_sim` và `controller` vẫn build được khi máy không có GTK. Trên WSL cần WSLg (Windows 11) để hiện cửa sổ.

1. Bấm **Quét thiết bị**, chọn thiết bị rồi bấm **Thêm vào vườn**. Để trống ô vườn thì dùng tên vườn trên server.
2. Chọn thiết bị, nhập mật khẩu và bấm **Kết nối**.
3. Dùng các tab **Thông tin**, **Điều khiển**, **Thông số**, **Nhật ký**; nút gạt ở mỗi dòng để bật/tắt; nút menu để đổi mật khẩu, chuyển vườn hoặc xóa thiết bị.

Số liệu tự cập nhật mỗi 2 giây. Lệnh mạng chạy ở luồng phụ (`GTask`) nên cửa sổ không bị treo khi thiết bị không phản hồi. Trước mỗi thay đổi, giao diện đọc lại `gardens.txt`, nên dùng chung thư mục `-d` với `controller` mà không ghi đè thay đổi của nhau.

#### Kiểm tra 15 tiêu chí bằng GUI và server

Chạy `make all gui`, mở `./bin/garden_sim config/garden1.conf` rồi mở `./bin/controller_gui -b 127.0.0.1` ở terminal thứ hai. Dùng vườn thử riêng khi đổi mật khẩu hoặc khôi phục mặc định.

| Tiêu chí | Điểm | Thao tác và kết quả cần kiểm tra |
|---|---:|---|
| 1. Truyền dòng | 1 | Mở Nhật ký để nhận nhiều dòng. Chạy `make test` để kiểm tra cả dòng bị chia nhỏ và nhiều dòng trong một lần đọc ở `common/net.c`. |
| 2. Socket server | 2 | Mở thêm GUI với `-b 127.0.0.1 -d /tmp/garden-demo-2`. Quét khi cửa sổ đầu đang cập nhật. `device/garden_sim.c` dùng `poll` cho UDP và TCP. |
| 3. Xác thực | 1 | Nhập sai mật khẩu, kiểm tra thiết bị chưa cho điều khiển. Server kiểm tra token với từng lệnh. |
| 4. Khởi tạo | 1 | Xem Thông số khi kết nối lần đầu. Dùng Mặc định và xác nhận để đặt lại cấu hình. |
| 5. Quét | 2 | Chọn Quét thiết bị, kiểm tra đủ bốn ID rồi thêm vào vườn. |
| 6. Kết nối | 2 | Chọn từng ID và kết nối bằng mật khẩu hiện tại. Di chuột lên số thiết bị trực tuyến để xem phân loại kết nối. |
| 7. Mật khẩu | 1 | Trong menu thiết bị, chọn Đổi mật khẩu. Kiểm tra lại từ ứng dụng thứ hai. |
| 8. Nguồn | 1 | Thử công tắc từng dòng và Bật tất cả / Tắt tất cả. Đối chiếu mục Nguồn trong Thông tin. |
| 9. Tưới | 1 | Lưu Hmin, Hmax, thể tích và lịch như `06:00,17:00`. |
| 10. Bón phân | 2 | Lưu Nmin, Pmin, Kmin, nồng độ C và thể tích V. Tự động bón theo ngưỡng NPK, chưa có lịch giờ riêng. |
| 11. Đèn | 1 | Lưu công suất và khung giờ như `18:00-22:00`. |
| 12. Chạy trực tiếp | 1 | Bật nguồn rồi thử Tưới ngay, Bón ngay và Bật đèn trong Điều khiển. Xem lại lịch sau khi chạy. |
| 13. Thông tin | 2 | Chọn lần lượt cảm biến, bơm, bộ bón phân và đèn. Đối chiếu Thông tin với giá trị vừa lưu. |
| 14. Nhật ký | 1 | So sánh Nhật ký từng thiết bị với `logs/<ID>.log` trên server. |
| 15. Quản lý vườn | 1 | Tạo, sửa tên và vị trí ở thanh bên. Chuyển thiết bị bằng menu, xóa vườn trống và mở lại để kiểm tra lưu trữ. |

Chạy `make test-gui` trong phiên đồ họa GTK 3 để thử với server và dữ liệu tạm. Bài thử gọi các hàm xử lý GTK và lớp mạng của GUI. Các thao tác hộp thoại và bố cục vẫn cần kiểm tra trực quan.

**Demo nhanh** (`controller` dòng lệnh)**:**
1. **2. Quét thiết bị**, rồi thêm thiết bị vào vườn.
2. **3. Kết nối thiết bị**, nhập mật khẩu `123456`.
3. Thử các mục **6–9**: thiết lập thông số, điều khiển trực tiếp, xem thông tin, xem log.
4. **1. Quản lý vườn**: xem chi tiết, thống kê tài nguyên, bật/tắt cả vườn.

Với tốc độ mặc định, một ngày mô phỏng chỉ khoảng 2,4 phút, nên có thể thấy các cơ chế tự động chạy ngay trên terminal của `garden_sim`.

## Chức năng và đối chiếu yêu cầu

| Yêu cầu | Cài đặt |
|---|---|
| Xử lý truyền dòng | `StreamBuf` (`common/net.c`) gom byte và tách thông điệp theo `\r\n`: xử lý được nửa thông điệp, nhiều thông điệp dính nhau, dòng quá dài |
| Vào/ra socket trên server | Một vòng `poll()` (`device/garden_sim.c`) phục vụ cùng lúc socket UDP quét, socket lắng nghe và mọi kết nối TCP |
| Xác thực | `CONNECT` kiểm tra mật khẩu, cấp token ngẫu nhiên gắn với App ID; mọi lệnh khác đều phải kèm token |
| Khởi tạo thông số | Khi khởi động, thiết bị nạp thông số từ `state/` hoặc dùng mặc định; `RESET` đặt lại từ app |
| Quét / kết nối thiết bị | Quét bằng UDP broadcast `SCAN` (menu 2); kết nối ở menu 3, hoặc tự hỏi mật khẩu khi chọn thiết bị chưa xác thực |
| Đổi mật khẩu | Menu 4, lệnh `CHPASS`; token của các app khác bị huỷ |
| Bật / tắt | Menu 5 cho từng thiết bị; menu 1 → 9 cho cả vườn (kiểm tra đúng ID trước khi gửi lệnh) |
| Thông số tưới | Menu 6: Hmin, Hmax, lượng nước V, lịch tưới. Tưới theo lịch nếu độ ẩm ≤ Hmax, và tưới khi độ ẩm < Hmin |
| Thông số bón phân | Menu 6: Nmin, Pmin, Kmin, nồng độ C, lượng nước V. Bón C×V gam khi một chất dưới ngưỡng |
| Thông số đèn | Menu 6: công suất P, các khung giờ (cho phép qua nửa đêm). Menu 6 → 3 xoá lịch tưới hoặc lịch đèn |
| Điều khiển trực tiếp | Menu 7, lệnh `RUN`, chạy song song với lịch |
| Lấy thông tin | Menu 8 (`INFO`); menu 1 → 8 thống kê tổng nước, phân bón, điện năng của cả vườn |
| Ghi log | `logs/<ID>.log`; xem từ app ở menu 9 (`LOG`) |
| Quản lý vườn | Menu 1: tạo, sửa tên/vị trí, xoá vườn, chuyển hoặc xoá thiết bị; lưu ở `data/gardens.txt` |

## Giao thức

Mỗi thông điệp là một dòng văn bản kết thúc bằng `\r\n`. Phản hồi có dạng `<mã> <nội dung>`.

```
UDP 9999   SCAN <app_id>                  -> DEVICE <id> <SENSOR|PUMP|FERTILIZER|LIGHT> <tcp_port> <ON|OFF> <vườn, hoặc ->
TCP        CONNECT <app_id> <password>    -> 200 <token> <id> <type>
           CHPASS  <token> <cũ> <mới>     -> 200
           POWER   <token> ON|OFF         -> 200
           INFO    <token>                -> 200 key=value ...
           SET     <token> key=value ...  -> 200
           RESET   <token>                -> 200
           RUN     <token> [tham số]      -> 200
           LOG     <token> [n]            -> 210 <k>, sau đó k dòng log
           QUIT                           -> 200
```

| Loại | Khoá `SET` | `RUN` |
|---|---|---|
| SENSOR | `interval` | đo ngay |
| PUMP | `hmin` `hmax` `vol` `times=06:00,17:00` | tưới `[lít]` |
| FERTILIZER | `nmin` `pmin` `kmin` `conc` `vol` | bón `[lít]` |
| LIGHT | `watt` `times=18:00-22:00` | bật `<phút>` (0 = huỷ) |

Mã lỗi:

| Mã | Ý nghĩa |
|---|---|
| `400` | sai tham số |
| `401` | token không hợp lệ |
| `403` | sai mật khẩu |
| `404` | lệnh lạ |
| `409` | thiết bị đang tắt |
| `500` | quá tải |

## Kiểm thử

```bash
make test              # unit test + độ phủ (thất bại nếu < 90%)
make coverage-html     # như make test, thêm báo cáo LCOV dạng HTML (cần: sudo apt install lcov)
make test-integration  # test tích hợp Python, chạy binary thật
make load-test         # test chịu tải
```

**Unit test.** Có 6 bộ test C trong `tests/unit/` và `tests/test_garden_store.c`, không dùng thư viện ngoài. Test controller giả lập người dùng nhập menu, chạy `garden_sim` thật làm thiết bị và dùng thêm server giả để tạo phản hồi lỗi.

Độ phủ dòng lệnh (`gcov`):

| File | Độ phủ |
|---|---|
| `atomic_file.c` | 88,2% |
| `net.c` | 96,5% |
| `device.c` | 97,9% |
| `device_settings.c` | 97,5% |
| `sim_session.c` | 99,0% |
| `garden_sim.c` | 97,0% |
| `garden_store.c` | 98,5% |
| `controller.c` | 97,0% |
| `device_menu.c` | 100% |
| `garden_menu.c` | 100% |
| `device_client.c` | 97,2% |
| **Tổng** | **98,0%** |

`controller_gui` có bài thử riêng (`make test-gui`), không tính vào độ phủ; phần dùng chung với `controller` (`device_client.c`, `garden_store.c`) nằm trong các test trên.

Báo cáo HTML nằm ở `build/coverage-html/index.html`, gồm độ phủ dòng, hàm và nhánh:

| Đại lượng | Đã chạy | Tổng | Tỷ lệ |
|---|---|---|---|
| Dòng thực thi | 1.751 | 1.787 | 98,0% |
| Hàm | 132 | 132 | 100% |
| Nhánh | 1.393 | 1.486 | 93,7% |

Phạm vi đo gồm server, `controller` dòng lệnh và phần dùng chung, không gồm `gui/`.

**Chịu tải.** Đo trên WSL2 qua localhost, chạy `run_load_test.sh -c 500 -r 400 -k 950`:

| Kịch bản | Kết quả |
|---|---|
| 500 client giữ kết nối | 200.000 lệnh, 0 lỗi, ~28.000 lệnh/s, p99 25 ms |
| Mỗi lệnh một kết nối mới | 40.000 lệnh, 0 lỗi, ~14.000 lệnh/s |
| 950 kết nối đồng thời | 0 lỗi |
| Pipeline 2000 lệnh | đủ phản hồi, đúng thứ tự |
| Quét UDP song song | không mất gói |
| Client không đọc phản hồi | bị ngắt sau ~2 s, các client khác vẫn được phục vụ |

**Giới hạn:**
- Tối đa 1000 kết nối mỗi process mô phỏng.
- Tối đa 256 phiên mỗi thiết bị.
- Server chỉ có một luồng.
- Mật khẩu và token truyền dạng văn bản thường.

## Cấu trúc

```
common/      protocol.h, net.c/h, atomic_file.c/h
device/      garden_sim.c, device.c/h, device_settings.c/h, sim_session.c/h
controller/  controller.c, controller_ui.h, device_client.c/h, device_menu.c/h, garden_menu.c, garden_store.c/h
gui/         gui_main.c, gui_task.c, gui_detail.c, gui_dialogs.c, gui.h
config/      garden1.conf, garden2.conf, two_gardens.conf
tests/       unit/, load/, test_*.py, coverage_report.py
```
