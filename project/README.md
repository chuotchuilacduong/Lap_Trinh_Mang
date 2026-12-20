# Mô phỏng điều khiển hệ thống chăm sóc vườn cây tự động

Hai chương trình C dùng socket POSIX, chạy trên Linux hoặc WSL:

- **`garden_sim`**: mô phỏng một vườn, gồm môi trường đất (độ ẩm, N, P, K) và các thiết bị: cảm biến, bơm tưới, bón phân NPK, đèn quang hợp. Mỗi thiết bị có ID, mật khẩu và cổng TCP riêng.
- **`controller`**: ứng dụng điều khiển dạng menu. Mỗi bản cài có App ID ngẫu nhiên, dùng để quản lý vườn, quét, kết nối và điều khiển thiết bị.

### Bảo vệ dữ liệu khi chạy nhiều controller

Danh sách vườn được ghi vào file tạm cùng thư mục, đồng bộ ra đĩa rồi đổi tên
nguyên tử; lỗi ghi không làm mất file cũ. File mới chỉ cho chủ sở hữu đọc/ghi.
Controller dùng khóa `<gardens.txt>.lock` và kiểm tra phiên bản đã đọc để từ chối
ghi đè thay đổi của controller khác. Khi gặp thông báo dữ liệu đã thay đổi,
ghi lại chỉnh sửa chưa lưu, khởi động lại controller rồi áp dụng lại.
Nên dùng thư mục `-d` riêng cho mỗi ứng dụng; cơ chế này không tự hợp nhất dữ liệu.
Khóa bảo vệ các controller cùng dùng cơ chế này trên hệ thống file cục bộ Linux.

### Tiếp tục phiên mô phỏng

`garden_sim` tạo `state/<ID nhỏ nhất của vườn>.session` khi chưa có file. File
giữ đồng hồ, môi trường đất, số đo gần nhất, lượng nước và phân đã dùng, điện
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
phiên. Thay đổi tập thiết bị bắt đầu phép mô phỏng mới, thiết lập của các
thiết bị đã có vẫn được đọc từ file `.state`.

## Chạy

```bash
make
./bin/garden_sim config/garden1.conf   # -s <phút mô phỏng/giây> (mặc định 10), -p <cổng quét>
./bin/controller                       # -b <địa chỉ broadcast>, -p <cổng quét>, -d <thư mục dữ liệu>
```

- **Mật khẩu thiết bị:** vườn 1 là `123456`, vườn 2 là `abcdef`.
- **Muốn có app thứ hai** (App ID khác): chạy `./bin/controller -d data2`.
- **Dữ liệu sinh ra khi chạy** (xoá bằng `make reset-data`):
  - `state/<ID>.state`: thông số và mật khẩu của thiết bị.
  - `state/<ID>.session`: bản ghi phiên mô phỏng để tiếp tục sau khi khởi động lại.
  - `logs/<ID>.log`: log hoạt động của thiết bị.
  - `data/`: App ID, danh sách vườn và token.
- **Khi chạy trên 2 máy** mà không quét thấy thiết bị (broadcast thường không qua được WSL2), dùng `-b <IP máy chạy garden_sim>`.

**Demo nhanh:**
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
UDP 9999   SCAN <app_id>                  -> DEVICE <id> <SENSOR|PUMP|FERTILIZER|LIGHT> <tcp_port> <ON|OFF>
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
| `device_settings.c` | 97,0% |
| `sim_session.c` | 97,5% |
| `garden_sim.c` | 93,4% |
| `garden_store.c` | 93,8% |
| `controller.c` | 93,3% |
| `device_menu.c` | 100% |
| `garden_menu.c` | 100% |
| **Tổng** | **96,6%** |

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
controller/  controller.c, controller_ui.h, device_menu.c/h, garden_menu.c, garden_store.c/h
config/      garden1.conf, garden2.conf
tests/       unit/, load/, test_*.py, coverage_report.py
```
