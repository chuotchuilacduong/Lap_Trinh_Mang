# Mô phỏng điều khiển hệ thống chăm sóc vườn cây tự động

Gồm 2 chương trình viết bằng C (socket POSIX):

| Chương trình | Vai trò |
|---|---|
| `bin/garden_sim` | Mô phỏng 1 vườn: môi trường đất (độ ẩm, N, P, K) và các thiết bị **cảm biến**, **tưới nước**, **bón phân NPK**, **đèn quang hợp**. Mỗi thiết bị có ID, mật khẩu, cổng TCP riêng. |
| `bin/controller` | Ứng dụng điều khiển cho người dùng (menu dòng lệnh): quản lý vườn, quét, kết nối, điều khiển thiết bị. |

## Biên dịch và chạy

```bash
cd project
make

# Terminal 1: chạy mô phỏng vườn 1 (có thể chạy thêm vườn 2 ở terminal khác)
./bin/garden_sim config/garden1.conf          # tùy chọn: -s <phút mô phỏng/giây> -p <cổng quét>
./bin/garden_sim config/garden2.conf

# Terminal 2: chạy ứng dụng điều khiển
./bin/controller                               # tùy chọn: -b <địa chỉ broadcast> -p <cổng quét> -d <thư mục dữ liệu>
./bin/controller -d data2                      # app thứ 2 với App ID khác
```

Mật khẩu mặc định: vườn 1 là `123456`, vườn 2 là `abcdef` (xem `config/*.conf`).

Dữ liệu sinh ra khi chạy (đã có trong `.gitignore`, xoá bằng `make reset-data`):

- `state/<ID>.state` – mật khẩu, trạng thái nguồn, thông số của từng thiết bị (giữ lại khi khởi động lại).
- `logs/<ID>.log` – log hoạt động của từng thiết bị.
- `data/app_id`, `data/gardens.txt` – App ID và danh sách vườn/thiết bị/token của ứng dụng.

## Kịch bản demo nhanh

1. Chạy `garden_sim config/garden1.conf`, chạy `controller`.
2. **2. Quét thiết bị** → thấy 4 thiết bị → thêm vào vườn mới (tạo vườn ngay khi thêm).
3. **3. Kết nối thiết bị** → nhập mật khẩu `123456` → nhận token.
4. **6. Thiết lập thông số**, **7. Điều khiển trực tiếp**, **8. Xem thông tin**, **9. Xem log**.
5. **1. Quản lý vườn → 3. Xem chi tiết vườn** để xem tổng quan trạng thái mọi thiết bị.
6. Mở app thứ 2 (`-d data2`), kết nối cùng thiết bị, rồi đổi mật khẩu từ app 1 → token của app 2 bị huỷ, app 2 phải kết nối lại.

Đồng hồ mô phỏng mặc định chạy 10 phút mô phỏng / 1 giây thực (1 ngày ≈ 2,4 phút), nên có thể quan sát
tưới theo lịch, tưới khi độ ẩm < Hmin, bón phân khi thiếu dinh dưỡng, đèn bật/tắt theo lịch ngay trên terminal của `garden_sim`.

## Mô hình mô phỏng

- Mỗi phút mô phỏng: độ ẩm giảm ~0,08 %, N/P/K giảm ~0,02–0,03 mg/kg (có nhiễu ngẫu nhiên).
- **Cảm biến**: ghi nhận độ ẩm, N, P, K mỗi `T` phút (`interval`).
- **Tưới nước** (2 cơ chế đồng thời): tưới `V` lít vào các thời điểm cố định nếu độ ẩm ≤ `Hmax`; tưới `V` lít khi độ ẩm < `Hmin`. 1 lít làm tăng 1,5 % độ ẩm.
- **Bón phân**: khi N < `Nmin` hoặc P < `Pmin` hoặc K < `Kmin` thì bón `C × V` gam phân hoà trong `V` lít nước.
- **Đèn**: phát sáng với công suất `P` W trong các khung giờ đã lập lịch hoặc khi được bật thủ công; tính điện năng tiêu thụ.
- Các cơ chế tự động theo ngưỡng có thời gian chờ 15 phút giữa 2 lần để tránh lặp liên tục.
- Khi thiết bị bị **tắt** (POWER OFF): không chạy cơ chế tự động, từ chối điều khiển trực tiếp (mã 409).

## Giao thức

Mọi thông điệp là văn bản, mỗi thông điệp 1 dòng kết thúc bằng `\r\n`.
Phản hồi có dạng `<mã> <nội dung>`.

### Quét (UDP, cổng 9999)

```
App  -> broadcast : SCAN <app_id>
Thiết bị -> App   : DEVICE <device_id> <SENSOR|PUMP|FERTILIZER|LIGHT> <tcp_port> <ON|OFF>
```

### Điều khiển (TCP, cổng riêng của từng thiết bị)

| Lệnh | Phản hồi thành công | Ý nghĩa |
|---|---|---|
| `CONNECT <app_id> <password>` | `200 <token> <device_id> <type>` | Xác thực, nhận token gắn với App ID |
| `CHPASS <token> <cũ> <mới>` | `200 ...` | Đổi mật khẩu, huỷ token của các app khác |
| `POWER <token> ON\|OFF` | `200 ...` | Bật / tắt thiết bị |
| `INFO <token>` | `200 key=value ...` | Lấy thông tin, thông số, trạng thái |
| `SET <token> key=value ...` | `200 ...` | Thiết lập thông số (kiểm tra hết rồi mới áp dụng) |
| `RESET <token>` | `200 ...` | Khởi tạo lại thông số mặc định |
| `RUN <token> [tham số]` | `200 ...` | Điều khiển trực tiếp |
| `LOG <token> [n]` | `210 <k>` + k dòng | Lấy n dòng log gần nhất |
| `QUIT` | `200 Tam biet` | Đóng kết nối |

Thông số `SET` theo loại thiết bị:

| Loại | Khoá | `RUN` |
|---|---|---|
| SENSOR | `interval` (T phút) | đo ngay |
| PUMP | `hmin`, `hmax`, `vol` (lít), `times=06:00,17:00` | `RUN <token> [lít]` tưới ngay |
| FERTILIZER | `nmin`, `pmin`, `kmin`, `conc` (g/lít), `vol` (lít) | `RUN <token> [lít]` bón ngay |
| LIGHT | `watt`, `times=18:00-22:00,04:00-06:00` | `RUN <token> <phút>` bật thủ công (0 = huỷ) |

Mã lỗi: `400` sai cú pháp/tham số, `401` token không hợp lệ, `403` sai mật khẩu,
`404` lệnh không hỗ trợ, `409` thiết bị đang tắt, `500` thiết bị quá tải.

## Đối chiếu yêu cầu

| Yêu cầu | Cài đặt |
|---|---|
| Xử lý truyền dòng | `common/net.c`: `StreamBuf` gom byte từ `recv()`, tách từng dòng theo `\r\n`, xử lý cả trường hợp nửa thông điệp / nhiều thông điệp dính nhau / dòng quá dài |
| Cơ chế vào/ra socket trên server | `device/garden_sim.c`: 1 vòng lặp `poll()` phục vụ đồng thời socket UDP quét, socket lắng nghe của mọi thiết bị và mọi kết nối TCP |
| Xác thực truy cập điều khiển | `CONNECT` kiểm tra mật khẩu, sinh token ngẫu nhiên (`/dev/urandom`) gắn với App ID; mọi lệnh khác phải kèm token |
| Khởi tạo thông số cho thiết bị | Thiết bị nạp thông số từ `state/` hoặc dùng mặc định khi khởi động; `RESET` khởi tạo lại từ app |
| Quét thiết bị | UDP broadcast `SCAN`, thiết bị trả `DEVICE ...`, app hiển thị loại + ID và thêm vào vườn |
| Kết nối thiết bị | Menu 3 (hoặc tự động khi chọn thiết bị chưa xác thực) |
| Đổi mật khẩu | Menu 4, lệnh `CHPASS` |
| Điều khiển bật tắt | Menu 5, lệnh `POWER` |
| Thông số bộ phận tưới nước | Menu 6: Hmin, Hmax, V, lịch tưới |
| Thông số bộ phận bón phân | Menu 6: Nmin, Pmin, Kmin, C, V |
| Thông số đèn quang hợp | Menu 6: công suất P, lịch chiếu sáng |
| Điều khiển trực tiếp | Menu 7, lệnh `RUN` (song song với cơ chế lập lịch) |
| Lấy thông tin, thông số từng loại thiết bị | Menu 8, lệnh `INFO` |
| Ghi log hoạt động trên mỗi thiết bị | `logs/<ID>.log`; xem từ app bằng menu 9 (`LOG`) |
| Quản lý thông tin vườn cây | Menu 1: tạo/sửa (tên, vị trí)/xoá vườn, xem chi tiết trạng thái, chuyển/xoá thiết bị; lưu ở `data/gardens.txt` |

## Kiểm thử

### Unit test và độ phủ (`make test`)

```bash
make test
```

Lệnh trên biên dịch mã nguồn với `--coverage`, chạy 5 bộ test, mỗi bộ trong một thư mục tạm riêng,
rồi tổng hợp độ phủ dòng lệnh bằng `gcov`. Lệnh **thất bại nếu độ phủ < 90%**.
Bộ test không cần thư viện ngoài: framework nhỏ nằm trong `tests/unit/test.h`.

| Bộ test | Đối tượng | Nội dung chính |
|---|---|---|
| `test_net` | `common/net.c` | nửa thông điệp, nhiều thông điệp dính nhau, dòng quá dài, tràn bộ đệm, timeout, mất kết nối, lỗi kết nối |
| `test_store` | `garden_store.c` | thêm/xoá/tìm vườn và thiết bị, danh sách đầy, lưu và đọc lại file, dòng hỏng |
| `test_device` | `device.c` | mọi lệnh của giao thức và mọi mã lỗi, phiên/token, đổi mật khẩu, kiểm tra tham số, lưu trạng thái, log, cơ chế tự động theo thời gian (tưới theo lịch/Hmin, bón phân, đèn qua nửa đêm, thời gian chờ) |
| `test_sim` | `garden_sim.c` | đọc cấu hình, cổng bị chiếm, vòng lặp `poll()` thật (quét UDP, pipeline, dòng quá dài, QUIT, giới hạn 1000 kết nối, dừng bằng tín hiệu) |
| `test_controller` | `controller.c` | mọi menu với dữ liệu nhập giả lập; chạy `garden_sim` thật làm thiết bị, cùng server giả để tạo phản hồi sai định dạng hoặc mất kết nối |

Kết quả hiện tại (59 test, tất cả đều đạt):

```
File                            Dong   Da chay    Do phu
common/net.c                      92        90     97.8%
device/device.c                  493       481     97.6%
device/garden_sim.c              165       163     98.8%
controller/garden_store.c         71        71    100.0%
controller/controller.c          457       450     98.5%
TONG                            1278      1255     98.2%
```

Xem các dòng chưa chạy: `python3 tests/coverage_report.py build/cov --show-missing`
(phần còn lại chủ yếu là nhánh `default` không thể xảy ra, lỗi `socket()` và nhánh terminal thật khi nhập mật khẩu).

### Kiểm thử chịu tải (`make load-test`)

```bash
make load-test                                   # mặc định: 200 client x 500 lệnh, 800 kết nối
./tests/load/run_load_test.sh -c 500 -r 400 -k 950   # tải nặng hơn
```

Script khởi động một `garden_sim` riêng (4 thiết bị, cổng 27001–27004), chạy `bin/load_test` (đa luồng) với 6 kịch bản,
sau đó kiểm tra server còn sống và in mức dùng bộ nhớ, số fd của server.

| Kịch bản | Mô tả | Tiêu chí đạt |
|---|---|---|
| 1. Kết nối bền vững | C client đồng thời, mỗi client R lệnh (70% INFO, 20% SET, 10% RUN) | 0 lỗi |
| 2. Kết nối ngắn | mỗi lệnh mở một kết nối mới (đúng cách controller hoạt động) | 0 lỗi |
| 3. Nhiều kết nối | mở K kết nối cùng lúc rồi xác thực tất cả | 0 lỗi |
| 4. Pipeline | gửi 2000 lệnh trong một lần `send` | nhận đủ 2000 phản hồi, đúng thứ tự |
| 5. Quét UDP | 20 luồng × 50 lần quét | mỗi lần quét nhận đủ phản hồi của mọi thiết bị |
| 6. Client chậm | một client gửi 2000 lệnh LOG nhưng không đọc | server ngắt client đó; client khác bị trễ ≤ 3 s |

Kết quả đo trên máy phát triển (WSL2, 16 nhân), cấu hình `-c 500 -r 400 -k 950`:

```
Kich ban                Yeu cau    Loi Thoi gian Thong luong   TB(ms)  p95(ms)  p99(ms)  Max(ms)
1. Ket noi ben vung      200000      0     7.09s    28196/s    15.74    20.50    25.39    44.40
2. Ket noi ngan           40000      0     2.85s    14018/s    34.35    41.85    46.00    61.03
3. Nhieu ket noi            950      0     0.37s     2544/s    18.56    26.93    27.83    27.97
4. Pipeline                2000      0     0.01s   296762/s     3.47     6.29     6.60     6.74
5. Quet UDP                1000      0     0.04s    26476/s     0.69     0.95     1.10     1.55
6. Client cham               40      0     5.40s        7/s    56.83    44.41  2091.22  2091.22
Server sau kiem thu: van hoat dong, bo nho 6220 kB, 12 fd dang mo
```

Giới hạn thiết kế và các biện pháp đã áp dụng để chịu tải:

- Mỗi process mô phỏng phục vụ tối đa 1000 kết nối đồng thời. Kết nối vượt quá nhận `500` rồi bị đóng.
- Mỗi thiết bị giữ tối đa 256 phiên (token). Khi đầy, phiên cũ nhất bị thay thế.
- Server chỉ có một luồng, nên mỗi socket có `SO_SNDTIMEO` = 1 s. Client không đọc phản hồi chỉ làm server dừng tối đa ~2 s, sau đó bị ngắt (`shutdown`) và mọi client khác được phục vụ tiếp.
- Lệnh `LOG` chỉ đọc phần đuôi file log, nên không chậm đi khi log lớn dần.

## Cấu trúc mã nguồn

```
project/
├── Makefile
├── common/        protocol.h (mã lệnh, mã phản hồi), net.c/h (đệm dòng, gửi/nhận, kết nối)
├── device/        garden_sim.c (vòng lặp poll, quét UDP), device.c/h (logic thiết bị, xử lý lệnh)
├── controller/    controller.c (menu người dùng), garden_store.c/h (lưu vườn & thiết bị)
├── config/        garden1.conf, garden2.conf (danh sách thiết bị cần mô phỏng)
└── tests/
    ├── unit/      test.h (framework), test_*.c (5 bộ unit test)
    ├── load/      load_test.c, run_load_test.sh (kiểm thử chịu tải)
    ├── run_unit_tests.sh
    └── coverage_report.py
```
