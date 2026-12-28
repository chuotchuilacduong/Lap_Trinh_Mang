#!/usr/bin/env bash
# Menu chạy kiểm thử. Cách dùng: ./test_menu.sh
cd "$(dirname "$0")" || exit 1

# Biên dịch rồi chạy 1 bộ unit test. Tham số thứ 2 (nếu có): file cần build thêm
unit() {
    # shellcheck disable=SC2086
    make --no-print-directory "build/cov/$1" ${2:-} && bash tests/run_unit_tests.sh build/cov "$1"
}

while true; do
    cat <<'MENU'

========== KIỂM THỬ ==========
 1. Tất cả unit test + độ phủ
 2. Gửi/nhận TCP
 3. Lưu danh sách vườn
 4. Thiết bị (mật khẩu, tưới, bón phân, đèn)
 5. Server (config, vòng lặp, khôi phục phiên)
 6. Menu dòng lệnh
 7. Test tích hợp
 0. Thoát
MENU
    read -rp "Chọn: " choice || { echo; exit 0; }
    echo
    case "$choice" in
        1) make --no-print-directory test ;;
        2) unit test_net ;;
        3) unit test_store && unit test_garden_store ;;
        4) unit test_device ;;
        5) unit test_sim ;;
        6) unit test_controller build/cov/garden_sim ;;
        7) make --no-print-directory test-integration ;;
        0) exit 0 ;;
        *) echo "Hãy nhập số từ 0 đến 7."; continue ;;
    esac
    result=$?
    echo
    if [ "$result" -eq 0 ]; then
        printf '\033[1;32m>>> ĐẠT\033[0m\n'
    else
        printf '\033[1;31m>>> KHÔNG ĐẠT\033[0m (xem lỗi ở trên)\n'
    fi
done
