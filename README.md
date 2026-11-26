# STM32 Yangin Algilama ve Alarm Kontrol Sistemi

STM32F407 / STM32F446 (SYSCLK = 84 MHz) hedef alinarak gelistirilmis, donanimdan bagimsiz saf C11 is mantigi, STM32 HAL cevre birimi suruculeri, donanimsiz uctan uca simulator ve birim test paketini iceren yangin algilama ve alarm kontrol sistemidir.

## Sistem Ozeti ve Mimari Kararlar

Sistem iki katmanli olarak tasarlanmistir:

1. **Donanimdan Bagimsiz Is Mantigi (`Core/Inc/fire_alarm.h`, `Core/Src/fire_alarm.c`)**:
   - Herhangi bir STM32 HAL basligina bagimli olmayan, dinamik bellek (`malloc`/`free`) ve kayan nokta (`float`/`double`) kullanmayan saf C11 durum makinesidir.
   - Ayni kaynak dosya hem hedef mikrodenetleyicide hem de bilgisayar uzerindeki birim test ve simulasyon hedeflerinde degisiklik olmadan derlenir.
2. **STM32F4 HAL Surucu ve Kesme Katmani (`Core/Src/main.c`, `Core/Src/stm32f4xx_it.c`, `Core/Src/stm32f4xx_hal_msp.c`)**:
   - `SYSCLK = 84 MHz` ic osilator (`HSI = 16 MHz`, `PLLM = 16`, `PLLN = 336`, `PLLP = 4`, `AHB = /1`, `APB1 = /2`, `APB2 = /1`) ile yapilandirilmistir; bu sayede STM32F407 ve STM32F446 kartlarinda harici kristal farkliliklarindan bagimsiz ayni saat agaci elde edilir.
   - `TIM2` Update Interrupt (`HAL_TIM_PeriodElapsedCallback`) ve `PC13` EXTI dusen kenar kesmesi (`HAL_GPIO_EXTI_Callback`) icinde yalnizca `volatile` bayraklar set edilir. ADC okuma, durum makinesi degerlendirmesi, GPIO guncelleme ve UART telemetri gonderimi ana `while (1)` dongusunde yurutulur.
   - Reset butonu icin `HAL_GetTick()` uzerinden 50 ms yazilimsal ark onleme (debounce) uygulanir; isaretsiz cikarma (`(uint32_t)(now - last_tick) >= 50U`) 32-bit sayac tasmasina karsi guvenlidir.
   - `ALARM` durumu kilitlidir (latched) ve `FAULT` durumuna gore onceliklidir: aktif yangin sirasinda bir sensor kablosunun kopmasi alarm cikislarini kapatmaz; ariza `fault_mask` ve `Fault LED` uzerinden bildirilir. Reset butonuna basildiginda taze ADC okumasi yapilarak sistemin `ALARM`, `NORMAL` veya `FAULT` durumuna gecisine karar verilir.

## Proje Klasor Yapisi

```text
.
├── Core/
│   ├── Inc/
│   │   ├── board_config.h       # Pin makrolari, ADC, esik, TIM2 ve debounce sabitleri
│   │   ├── fire_alarm.h         # Saf C11 FSM, ariza maskesi ve telemetri arayuzu
│   │   ├── main.h               # HAL/SIMULATION_MODE baslik koprusu
│   │   └── stm32f4xx_it.h       # Kesme isleyici bildirimleri
│   └── Src/
│       ├── fire_alarm.c         # Saf C11 donusum, hata tespiti, FSM ve reset mantigi
│       ├── main.c               # HAL baslatma, callback'ler, ana dongu ve SIMULATION_MODE
│       ├── stm32f4xx_hal_msp.c  # ADC1, TIM2, USART2 icin GPIO ve NVIC MSP yapilandirmasi
│       └── stm32f4xx_it.c       # SysTick, TIM2 ve EXTI15_10 IRQ yonlendirmeleri
├── Sim/
│   └── sim_main.c               # 13 adimlik uctan uca donanimsiz senaryo simulatoru
├── Tests/
│   └── test_fire_alarm.c        # Sinir deger ve FSM gecis birim test paketi
├── Makefile                     # make test, make sim, make clean hedefleri
├── .gitignore
└── README.md
```

## Pin ve Cevre Birimi Tablosu

| Pin  | Cevre Birimi / Mod              | Yon    | Islev                                            |
|------|---------------------------------|--------|--------------------------------------------------|
| PA0  | ADC1_IN0 (Analog, No Pull)      | Giris  | Duman sensoru analog girisi (0-3.3 V, 12-bit)    |
| PA1  | ADC1_IN1 (Analog, No Pull)      | Giris  | TMP36 sicaklik sensoru analog girisi (12-bit)    |
| PA2  | USART2_TX (AF7, Push-Pull)      | Cikis  | UART telemetri gonderimi (115200 bps, 8N1)       |
| PA3  | USART2_RX (AF7, Pull-Up)        | Giris  | UART alim hatti                                  |
| PB0  | GPIO Output (Push-Pull, Low)    | Cikis  | Alarm LED (`HIGH` = ALARM aktif)                 |
| PB1  | GPIO Output (Push-Pull, Low)    | Cikis  | Buzzer (`HIGH` = ALARM aktif)                    |
| PB2  | GPIO Output (Push-Pull, Low)    | Cikis  | Fault LED (opsiyonel, `HIGH` = sensor/ADC ariza) |
| PC13 | EXTI13 (Falling Edge, Pull-Up)  | Giris  | Harici Reset butonu (50 ms yazilimsal debounce)  |

## TIM2 1 Saniye Periyot Hesabi

STM32F4 mimarisinde `AHB = 84 MHz` ve `APB1 prescaler = /2` (`42 MHz`) secildiginde APB1 zamanlayici saati otomatik olarak `2 x APB1 = 84 MHz` olur.

$$f_{\text{update}} = \frac{f_{\text{TIM2}}}{(\text{PSC} + 1) \times (\text{ARR} + 1)} = \frac{84\,000\,000}{(8399 + 1) \times (9999 + 1)} = \frac{84\,000\,000}{8400 \times 10000} = 1\text{ Hz}$$

Buna gore `PSC = 8399` ve `ARR = 9999` degerleri tam `1.0 s` periyotlu Update Interrupt uretir.

## Sensor Donusum Formulleri ve Hata Tespiti

### 1. ADC Ham Degerinden Gerilime Donusum (12-bit, Vref = 3300 mV)

$$V_{\text{mV}} = \left\lfloor \frac{\text{ADC}_{\text{raw}} \times 3300}{4095} \right\rfloor$$

### 2. Duman Sensoru (Dogrusal Olcek: 200 mV -> 0 ppm, 3000 mV -> 1000 ppm)

- $V_{\text{mV}} \le 200\text{ mV} \Rightarrow 0\text{ ppm}$
- $V_{\text{mV}} \ge 3000\text{ mV} \Rightarrow 1000\text{ ppm}$
- Ara degerler icin:

$$\text{Smoke}_{\text{ppm}} = \left\lfloor \frac{(V_{\text{mV}} - 200) \times 1000}{3000 - 200} \right\rfloor$$

- Alarm esigi: `>= 300 ppm` (ADC = 1291 degerinde 1040 mV -> 300 ppm).

### 3. Sicaklik Sensoru (TMP36: 500 mV Ofset, 10 mV/C Egim, Sabit Noktali `int16_t`)

`10 mV = 1.0 C = 10 deci-Celsius` oldugu icin `1 mV = 0.1 C` esitligi dogrudan tamsayi cikarmasiyla saglanir:

$$T_{\text{deci-C}} = V_{\text{mV}} - 500$$

- Ornek: `ADC = 930` -> `749 mV` -> `249` (`24.9 C`).
- Negatif sicaklik ornegi: `ADC = 620` -> `499 mV` -> `-1` (`-0.1 C`).
- Alarm esigi: `>= 550` (`55.0 C`, ADC = 1303 degerinde 1050 mV -> 550).

### 4. Live-Zero Sensor Hata Tespiti ve Ariza Maskesi

Gecerli ADC araligi `[200 .. 3900]` (~161 mV .. ~3143 mV) olarak tanimlanmistir.

| Hata Kodu            | Bit Maskesi | Tetikleme Kosulu                                      |
|----------------------|-------------|-------------------------------------------------------|
| `FAULT_NONE`         | `0x00`      | Hata yok                                              |
| `FAULT_SMOKE_SENSOR` | `0x01`      | Duman ADC `< 200` (kopuk/GND kisa) veya `> 3900` (VCC)|
| `FAULT_TEMP_SENSOR`  | `0x02`      | Sicaklik ADC `< 200` veya `> 3900`                    |
| `FAULT_ADC_READ`     | `0x04`      | `HAL_ADC_*` okuma veya zaman asimi hatasi             |

## Sonlu Durum Makinesi (FSM) Diyagrami

```text
                 sensor arizasi (ADC<200, ADC>3900, okuma hatasi)
                 [streak = 0]
               +---------------------------------------------------+
               |                                                   v
         +------------+                                      +-----------+
   +---->|   NORMAL   |<-------------------------------------|   FAULT   |
   |     | LED=0 BUZ=0|   tum sensorler gecerli araliga      | LED=0     |
   |     | FLT=0      |   dondu (fault_mask == 0x00)         | BUZ=0     |
   |     +------------+                                      | FLT=1     |
   |       ^  |  |                                           +-----------+
   |       |  |  +--- esik asildi (1/3, 2/3): streak++             ^
   |       +--+       esik alti: streak = 0                        |
   |          |                                                    |
   |          | esik asildi (3/3 ardisik)                          |
   |          v                                                    |
   |     +------------+                                            |
   |     |   ALARM    |<---+  Reset yok / yangin suruyor           |
   |     | (KILITLI)  |----+  (sensor arizasi olsa bile            |
   |     | LED=1 BUZ=1|        ALARM aktif kalir, FLT=1 olur)      |
   |     | FLT=ariza  |--------------------------------------------+
   |     +------------+  Reset butonu + yangin bitti + fault_mask != 0x00
   |           |
   +-----------+
     Reset butonu + yangin bitti + fault_mask == 0x00
     [streak = 0]
```

## Derleme ve Dogrulama Adimlari

Sistem standart C11 derleyicisi (`cc` / `clang` / `gcc`) ve `make` araci ile `-std=c11 -Wall -Wextra -Werror -Wpedantic` bayraklari altinda uyari olmadan derlenir.

### Birim Testlerini Calistirma

```bash
make test
```

Beklenen sonuc: 8/8 test grubunun tamamindan `[PASS]` ve 0 derleyici uyarisi.

### 13 Adimlik Simulasyonu Calistirma

```bash
make sim
```

### Derleme Ciktilarini Temizleme

```bash
make clean
```

## Gercek Simulasyon UART Cikti Ornegi

`make sim` komutu calistirildiginda elde edilen 13 adimlik gercek terminal ciktisi asagidaki gibidir:

```text
=== STM32 Yangin Algilama ve Alarm Kontrol Sistemi Simulasyonu ===
Esikler: Duman >= 300 ppm | Sicaklik >= 55.0 C | Onay: 3 olcum
Live-Zero Sinirlari: ADC [200 .. 3900]

[t=0000s] STATE:NORMAL | SMOKE:  72 ppm (ADC: 500) | TEMP: 24.9 C (ADC: 930) | STREAK:0/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]
[t=0001s] STATE:NORMAL | SMOKE: 331 ppm (ADC:1400) | TEMP: 25.7 C (ADC: 940) | STREAK:1/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]
[t=0002s] STATE:NORMAL | SMOKE: 345 ppm (ADC:1450) | TEMP: 26.5 C (ADC: 950) | STREAK:2/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]
[t=0003s] STATE:NORMAL | SMOKE:  78 ppm (ADC: 520) | TEMP: 24.9 C (ADC: 930) | STREAK:0/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]
[t=0004s] STATE:FAULT  | SMOKE:   0 ppm (ADC:  50) | TEMP: 24.9 C (ADC: 930) | STREAK:0/3 | FAULT:0x01 | OUT[LED:0 BUZ:0 FLT:1]
[t=0005s] STATE:FAULT  | SMOKE:   0 ppm (ADC:  50) | TEMP:272.3 C (ADC:4000) | STREAK:0/3 | FAULT:0x03 | OUT[LED:0 BUZ:0 FLT:1]
[t=0006s] STATE:NORMAL | SMOKE:  72 ppm (ADC: 500) | TEMP: 24.9 C (ADC: 930) | STREAK:0/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]
[t=0007s] STATE:NORMAL | SMOKE: 374 ppm (ADC:1550) | TEMP: 58.7 C (ADC:1350) | STREAK:1/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]
[t=0008s] STATE:NORMAL | SMOKE: 403 ppm (ADC:1650) | TEMP: 63.6 C (ADC:1410) | STREAK:2/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]
[t=0009s] STATE:ALARM  | SMOKE: 432 ppm (ADC:1750) | TEMP: 68.4 C (ADC:1470) | STREAK:3/3 | FAULT:0x00 | OUT[LED:1 BUZ:1 FLT:0]
[t=0010s] STATE:ALARM  | SMOKE: 417 ppm (ADC:1700) | TEMP: 66.8 C (ADC:1450) | STREAK:3/3 | FAULT:0x00 | OUT[LED:1 BUZ:1 FLT:0]
[EVENT] Reset reddedildi: Alarm kosullari devam ediyor.
[t=0011s] STATE:ALARM  | SMOKE:  66 ppm (ADC: 480) | TEMP: 24.9 C (ADC: 930) | STREAK:3/3 | FAULT:0x00 | OUT[LED:1 BUZ:1 FLT:0]
[t=0012s] STATE:ALARM  | SMOKE:  66 ppm (ADC: 480) | TEMP: 24.9 C (ADC: 930) | STREAK:3/3 | FAULT:0x00 | OUT[LED:1 BUZ:1 FLT:0]
[EVENT] Reset basarili: Sistem NORMAL durumuna dondu.
[t=0012s] STATE:NORMAL | SMOKE:  66 ppm (ADC: 480) | TEMP: 24.9 C (ADC: 930) | STREAK:0/3 | FAULT:0x00 | OUT[LED:0 BUZ:0 FLT:0]

=== Simulasyon tamamlandi (13 adim) ===
```
