# Hướng dẫn cải tiến và kiểm tra điều khiển động cơ DC trên Proteus

## 1. Mục tiêu

Project [TestDCMotorIR2110](/E:/EDR/DC Motor/TestDCMotorIR2110) dùng STM32F103C8T6 điều khiển động cơ DC bằng cầu H IR2110.

Project hướng đến mô phỏng hai vòng điều khiển:

1. Vòng tốc độ ngoài nhận tốc độ đặt và tốc độ phản hồi.
2. Vòng dòng điện trong nhận dòng đặt và dòng điện phản hồi.

Dữ liệu đặt và phản hồi được gửi qua USART2 và hiển thị trên Virtual Terminal của Proteus.

## 2. Các chân sử dụng

| Chức năng | Chân STM32 | Cấu hình |
|---|---|---|
| PWM HIN1 và LIN1 | PA8, PA7 | TIM1 Channel 1 và Channel 1N |
| PWM HIN2 và LIN2 | PA9, PB0 | TIM1 Channel 2 và Channel 2N |
| Phản hồi tốc độ encoder | PA0 | TIM2 Channel 1, input capture |
| Phản hồi dòng điện | PA1 | ADC1 Channel 1 |
| UART TX | PA2 | USART2_TX |
| UART RX | PA3 | USART2_RX |
| LED trạng thái | PC13 | GPIO Output |

## 3. Cấu hình USART cho Proteus

Trong source, USART2 được cấu hình:

```text
Baud rate: 115200
Data: 8 bit
Parity: None
Stop bit: 1
```

Trong Proteus:

1. Thêm `Virtual Terminal`.
2. Kết nối PA2 (USART2_TX) của STM32 với RXD của Virtual Terminal.
3. Kết nối TXD của Virtual Terminal với PA3 (USART2_RX) của STM32.
4. Double-click Virtual Terminal.
5. Chọn baud rate `115200`.
6. Chọn chế độ `8N1`.

Lưu ý quan trọng: Virtual Terminal trong sơ đồ Proteus hiện tại có thể đang cài `9600 baud`. Khi đó phải đổi thành `115200` để khớp với firmware.

## 4. Thay đổi phần điều khiển

### 4.1. Vòng tốc độ ngoài

Vòng ngoài nhận:

- Tốc độ đặt: `speed_setpoint_rpm`
- Tốc độ phản hồi: `speed_feedback_rpm`
- Chu kỳ: `20 ms`

Sai lệch được tính:

```text
speed_error = speed_setpoint - speed_feedback
```

Đầu ra của vòng tốc độ là dòng đặt:

```text
current_setpoint_a
```

Thông số placeholder trong source:

```c
speed_pid.kp = 0.10f;
speed_pid.ki = 0.01f;
speed_pid.kd = 0.00f;
```

### 4.2. Vòng dòng điện trong

Vòng trong nhận:

- Dòng đặt từ vòng tốc độ.
- Dòng phản hồi đọc từ ADC1/PA1.
- Chu kỳ: `10 ms`

Đầu ra của vòng dòng là duty PWM:

```text
duty = 0 ... 95%
```

Thông số placeholder trong source:

```c
current_pid.kp = 20.0f;
current_pid.ki = 2.0f;
current_pid.kd = 0.00f;
```

Sau khi tính được giá trị PID phù hợp, thay các thông số này trong source.

## 5. Các thông số cần cập nhật

Các thông tin sau cần thay theo mô hình động cơ hoặc thiết bị trong Proteus:

```c
ENCODER_PULSES_PER_REV
ADC_VREF_MV
ADC_MAX
CURRENT_SENSOR_OFFSET_MV
CURRENT_SENSOR_SCALE_MV_PER_A
```

Ví dụ cho ADC 12-bit và tham chiếu 3.3 V:

```text
ADC_VREF_MV = 3300
ADC_MAX = 4095
```

Ví dụ cam biến dòng cân bằng ở 1.65 V:

```text
CURRENT_SENSOR_OFFSET_MV = 1650
CURRENT_SENSOR_SCALE_MV_PER_A = 100
```

Giá trị `100 mV/A` chỉ là ví dụ. Cần thay bằng độ nhạy của cam biến dòng thực tế hoặc mô phỏng.

## 6. Các lệnh UART

### Đặt tốc độ

```text
SET_SPEED:1000
```

Quay thuận 1000 rpm.

```text
SET_SPEED:-500
```

Quay ngược 500 rpm.

```text
SET_SPEED:0
```

Dừng và đặt dòng đặt về 0.

### Điều khiển trực tiếp

```text
FWD:50
```

Quay thuận với duty 50%.

```text
REV:50
```

Quay ngược với duty 50%.

```text
BRAKE
STOP
COAST
FREQ:10000
```

### Chỉnh PID qua UART

Định dạng:

```text
PID_SPEED:kp,ki,kd
PID_CURRENT:kp,ki,kd
```

Ví dụ:

```text
PID_SPEED:0.10,0.01,0
PID_CURRENT:20,2,0
```

Kết quả biến được báo về terminal.

### Telemetry

```text
GET
```

In một lần dữ liệu phản hồi.

```text
TELEMETRY_ON
```

In dữ liệu tự động mỗi 500 ms khi terminal rảnh; tạm dừng khi đang nhập lệnh và tiếp tục sau khi xử lý lệnh.

```text
TELEMETRY_OFF
```

Tắt thông tin telemetry định kỳ.

## 7. Chuỗi dữ liệu trên terminal

Chuỗi telemetry dự kiến có dạng:

```text
SPEED_SET=1000.0,SPEED_FB=980.0,CURRENT_SET=1.250,CURRENT_FB=1.230,DUTY=52.0,ADC=2158
```

Ý nghĩa:

- `SPEED_SET`: tốc độ đặt, đơn vị rpm.
- `SPEED_FB`: tốc độ phản hồi, đơn vị rpm.
- `CURRENT_SET`: dòng đặt, đơn vị ampere.
- `CURRENT_FB`: dòng phản hồi, đơn vị ampere.
- `DUTY`: duty PWM hiện tại, phần trăm.
- `ADC`: giá trị ADC thô, từ 0 đến 4095.

## 8. Kết nối phản hồi trong Proteus

### Phản hồi tốc độ

Kết nối encoder/tachometer hoặc dạng xung mô phỏng vào PA0.

Chương trình TIM2 đang đọc hai cạnh bằng capture:

- `gu32_T1`: thời điểm cạnh đầu.
- `gu32_T2`: thời điểm cạnh thứ hai.
- `gu16_TIM2_OVC`: số lần timer tràn.
- `gu32_Ticks`: khoảng thời gian xung.

Sau khi thay `ENCODER_PULSES_PER_REV`, dòng phản hồi được quy đổi sang RPM.

### Phản hồi dòng điện

Kết nối nguồn mô phỏng dòng điện hoặc cảm biến dòng vào PA1.

ADC đọc điện áp PA1, chuyển sang dòng điện bằng offset và độ nhạy cam biến.

Nếu chưa có mạch cam biến dòng, có thể tạm cấp một điện áp tương ứng vào PA1:

```text
1.65 V tương ứng dòng 0 A
1.66 V tương ứng dòng khoảng 0.1 A
1.67 V tương ứng dòng khoảng 0.2 A
```

Chỉ áp dụng khi `CURRENT_SENSOR_OFFSET_MV = 1650` và `CURRENT_SENSOR_SCALE_MV_PER_A = 100`. Đây chỉ là cách thử phép đo ADC, không phải phản hồi dòng thực từ động cơ. PA1 không được vượt quá 3.3 V; nguồn áp thử phải dùng chung GND với STM32.

## 9. Kiểm tra PWM

Dùng Oscilloscope trong Proteus quan sát:

- PA8 và PA7.
- PA9 và PB0.
- Điện áp hai đầu động cơ.

Kết quả mong đợi:

```text
SET_SPEED:1000
FWD:50
```

- Chỉ một nhánh hoạt động.
- Một bridge tạo PWM.
- Nhánh còn lại giữ low-side ON.
- Duty thay đổi theo dòng đặt và dòng phản hồi.

```text
SET_SPEED:-500
```

- Nhánh đảo chiều được kích hoạt.
- Dòng PWM đảo sang chiều ngược.

```text
STOP
```

- So sánh PWM về 0.
- Motor ở trạng thái coast.

## 10. Quy trình chạy thử trên Proteus

1. Mở [DC Motor Ir2110.pdsprj](/E:/EDR/DC Motor/DC Motor Ir2110.pdsprj).
2. Kiểm tra STM32 đang nạp:

   ```text
   TestDCMotorIR2110/Debug/TestDCMotorIR2110.hex
   ```

3. Đặt Virtual Terminal baud `115200`.
4. Chạy mô phỏng.
5. Kiểm tra terminal có hiển thị dòng:

   ```text
   Motor Control Ready.
   ```

6. Gửi:

   ```text
   GET
   ```

7. Gửi:

   ```text
   TELEMETRY_ON
   ```

8. Gửi tốc độ đặt:

   ```text
   SET_SPEED:500
   ```

9. Quan sát:
   - Duty PWM.
   - Tốc độ phản hồi.
   - Dòng đặt.
   - Dòng phản hồi.
   - Xung encoder.

10. Thay đổi PID khi có dữ liệu thực nghiệm:

    ```text
    PID_SPEED:Kp,Ki,Kd
    PID_CURRENT:Kp,Ki,Kd
    ```

## 11. Trường hợp thiếu thư viện ADC HAL

Source hiện có thể dùng ADC trực tiếp bằng register. Nếu mở lại bằng STM32CubeIDE hoặc chuyển sang HAL ADC, cần:

1. Mở `TestDCMotorIR2110.ioc`.
2. Chọn `ADC1`.
3. Cấu hình PA1 thành `ADC1_IN1`.
4. Bật module `HAL_ADC_MODULE_ENABLED`.
5. Thêm các file:

   ```text
   stm32f1xx_hal_adc.c
   stm32f1xx_hal_adc_ex.c
   stm32f1xx_hal_adc.h
   stm32f1xx_hal_adc_ex.h
   ```

6. Nối ADC vào build Makefile hoặc cho STM32CubeIDE generate lại.
7. Clean build rồi tạo lại HEX.

Khi dùng ADC1 trực tiếp bằng register, cấu hình regular trigger ở chế độ software (`EXTSEL = SWSTART`) và bật `EXTTRIG` cùng `SWSTART` khi bắt đầu mỗi phép đo. Nếu chỉ đợi cờ `EOC` mà không khởi động conversion đúng cách, vòng điều khiển có thể bị kẹt và UART không còn echo lệnh.

## 12. Xử lý đứng màn hình sau khi gửi GET

Sau khi gửi `GET`, nếu Virtual Terminal ngừng nhận dữ liệu hoặc STM32 không trả lời, kiểm tra theo thứ tự sau.

### 12.1. Kiểm tra hàm nhận UART

Không gọi `HAL_UART_Transmit(..., HAL_MAX_DELAY)` bên trong `HAL_UART_RxCpltCallback()`. Ngắt RX không nên chờ truyền dữ liệu vô thời hạn vì có thể làm ngắt hoặc chuỗi truyền bị treo.

Callback ngắt không truyền UART trực tiếp để tránh chờ truyền trong ngắt. Callback đưa ký tự nhận được vào hàng đợi echo; vòng lặp chính gửi các ký tự này lên Virtual Terminal, bao gồm cả thao tác Backspace. Callback chỉ làm các công việc sau:

- Kiểm tra ký tự nhận được.
- Xử lý Backspace.
- Đưa ký tự vào hàng đợi echo để vòng lặp chính hiển thị lại ký tự vừa gõ.
- Đánh dấu `rx_complete` khi gặp `\r`, `\n` hoặc hết buffer.
- Khởi động lại `HAL_UART_Receive_IT()` khi chưa nhận xong.

Sau khi `rx_complete = 1` và hàng đợi echo đã được gửi hết, luồng chính gọi `UART_Process_Command()` và gửi kết quả qua `printf()`.

### 12.2. Gửi đúng định dạng lệnh

Gửi `GET` rồi nhấn Enter. Nếu Terminal gửi ký tự từng lần mà không gửi Enter, có thể gửi thủ công:

```text
GET\r
```

hoặc:

```text
GET\n
```

Không gửi có dấu ngoặc kép:

```text
"GET"
```

### 12.3. Kiểm tra đúng baud

Virtual Terminal và firmware phải dùng cùng baud:

```text
USART2 firmware: 115200
Virtual Terminal: 115200
Data: 8 bit
Parity: None
Stop: 1
```

Nếu Virtual Terminal đang cài `9600`, dòng ban đầu có thể hiển thị sai ký tự hoặc không nhận `GET`. Khi đó phải đổi Virtual Terminal sang `115200`; không sửa riêng baud của STM32 trong `.ioc` hoặc source nếu chưa cần.

### 12.4. Build và nạp lại HEX

Thay đổi callback UART không tự cập nhật sang Proteus:

1. Clean project trong STM32CubeIDE.
2. Build project.
3. Kiểm tra không còn lỗi compile/link.
4. Tạo hoặc cập nhật:

   ```text
   TestDCMotorIR2110/Debug/TestDCMotorIR2110.hex
   ```

5. Double-click STM32 trong Proteus.
6. Kiểm tra field `Program File` trỏ tới HEX mới.
7. Nạp lại HEX.
8. Nhấn Reset cho STM32.
9. Chạy lại mô phỏng.

Đảm bảo thời gian sửa đổi của file `.hex` mới hơn source sau khi build. Nếu source đã thay đổi nhưng `.hex` vẫn là bản cũ, Proteus tiếp tục chạy firmware cũ dù đường dẫn `Program File` đúng.

### 12.5. Kiểm tra đường PA2/PA3

- TX trên STM32 phải là PA2.
- RX trên STM32 phải là PA3.
- TX của STM32 nối sang RX của Virtual Terminal.
- RX của STM32 nối sang TX của Virtual Terminal.

Nối chéo TX-RX giống cách nối một cổng UART vật lý.

### 12.6. Kiểm tra kết quả lệnh GET

Sau `GET`, terminal phải in một chuỗi:

```text
SPEED_SET=...,SPEED_FB=...,CURRENT_SET=...,CURRENT_FB=...,DUTY=...,ADC=...
```

Nếu terminal không in chuỗi, thử theo thứ tự:

1. Gửi `TELEMETRY_ON`.
2. Gửi `GET`.
3. Gửi lại `STOP`.
4. Kiểm tra kết nối PA2/PA3.
5. Kiểm tra baud 115200.
6. Reset mô phỏng và nạp lại HEX.

### 12.7. Dấu hiệu Treo trong ngắt

Nếu chương trình đứng ngay sau ký tự Enter:

- Kiểm tra lại UART RX callback không còn truyền bằng `HAL_MAX_DELAY`.
- Kiểm tra `rx_complete` được đặt lại về `0` sau `UART_Process_Command()`.
- Kiểm tra `rx_index` được đặt lại về `0`.
- Kiểm tra UART RX được kích hoạt lại bằng `HAL_UART_Receive_IT()`.

Luồng đúng sau xử lý lệnh:

```text
Nhận '\r' hoặc '\n'
-> rx_complete = 1
-> luồng main gọi UART_Process_Command()
-> rx_complete = 0
-> rx_index = 0
-> HAL_UART_Receive_IT() nhận lại ký tự đầu tiên
```

## 13. Các điểm cần lưu ý

- Virtual Terminal và USART firmware phải cùng baud.
- Không nên đặt duty trên 95% trong lệnh `FWD` và `REV`.
- Duty PID nên giới hạn để tránh shock động cơ.
- Không thay đổi giá trị PID chỉ dựa trên dự đoán; nên quan sát overshoot và thời gian ổn định.
- Nếu phản hồi tốc độ bằng nhau 0, kiểm tra PA0, TIM2 và encoder.
- Nếu phản hồi dòng bằng offset, kiểm tra PA1 và công thức ADC.
- Sau khi sửa source hoặc ADC configuration, phải rebuild `.hex` rồi nạp lại vào STM32 trong Proteus.

## 14. Cảnh báo khi chạy mô phỏng Proteus

### 14.1. Cảnh báo APB1 overclocked

Trong cấu hình hiện tại, `SystemClock_Config()` đặt `APB1CLKDivider = RCC_HCLK_DIV2`; file `.ioc` cũng đặt APB1 `/2`, tương ứng PCLK1 = 36 MHz khi HCLK = 72 MHz. Đây là giới hạn đúng của STM32F103, vì vậy không cần đổi clock thêm. Nếu Proteus vẫn báo APB1 overclocked:

1. Kiểm tra STM32 trong sơ đồ đang nạp đúng file `.hex` mới build từ project này.
2. Reset mô phỏng và xem cảnh báo có còn xuất hiện sau khi MCU khởi tạo xong không.
3. Nếu cảnh báo vẫn lặp lại, kiểm tra cấu hình clock trong file `.hex`/project đang chạy và thuộc tính clock của MCU trong Proteus.

Timer APB1 vẫn nhận clock 72 MHz khi prescaler APB1 lớn hơn 1; không tăng PCLK1 lên 72 MHz để xử lý cảnh báo này.

### 14.2. Logic contention trên các net MCU và cầu H

Logic contention nghĩa là có nhiều nguồn cùng lái một net với mức logic khác nhau. Không thể xác định chính xác nguồn gây tranh chấp chỉ từ tên net trong cửa sổ Messages; cần mở sơ đồ và lần theo từng net được báo.

Theo cấu hình source và `.ioc` hiện tại:

- USART2 dùng PA2 (TX) và PA3 (RX); không cần chuyển UART sang USART2 lần nữa.
- PA8 và PA9 đang được cấu hình làm TIM1_CH1 và TIM1_CH2, là hai ngõ PWM điều khiển cầu H.
- PA0 là ngõ vào TIM2_CH1 để đo tốc độ; firmware không dùng PA10 làm chân đo tốc độ.
- Thuộc tính `Use MCO pin` của MCU trong sơ đồ Proteus hiện đang tắt.

Vì vậy, cảnh báo có tên `U1_USART1_TX`, `U1_MCO`, `SPEED_CHECK`, `HN1` hoặc `HN2` không tự chứng minh rằng firmware đang bật USART1, MCO, hoặc cấu hình PA10 thành output. Trên sơ đồ, kiểm tra các net tương ứng và đảm bảo mỗi net chỉ có một nguồn output chủ động; các tín hiệu encoder/tốc độ phải đi vào PA0, không nối chung với một output MCU hay nguồn xung khác. Kiểm tra PA8/PA9 chỉ nối tới ngõ vào điều khiển driver, không bị nối chung với output khác. Không nối trực tiếp hai output của MCU, nguồn xung, hoặc output driver vào cùng một net.

Chỉ thay đổi pin mapping hoặc dây nối sau khi xác định được chính xác hai nguồn đang tranh chấp; không chuyển chân PWM/UART theo tên net phỏng đoán.

### 14.3. Mô phỏng chậm hơn thời gian thực

Cảnh báo `Simulation is not running in real time due to excessive CPU load` thường chỉ cho biết Proteus không mô phỏng kịp tốc độ thời gian thực, không đồng nghĩa firmware bị dừng. Giảm tải bằng cách tắt bớt trace/debug của MCU, animation, graph và probe không cần thiết; đồng thời giảm tần suất telemetry. Không thay đổi clock hoặc tần số PWM nếu chưa xác nhận yêu cầu điều khiển và giới hạn phần cứng.
