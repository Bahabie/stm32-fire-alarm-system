# STM32 Yangin Algilama ve Alarm Kontrol Sistemi

[![CI](https://github.com/Bahabie/stm32-fire-alarm-system/actions/workflows/ci.yml/badge.svg)](https://github.com/Bahabie/stm32-fire-alarm-system/actions/workflows/ci.yml)

STM32F407 / STM32F446 (SYSCLK = 84 MHz) hedef alinarak gelistirilmis, donanimdan bagimsiz saf C11 is mantigi, STM32 HAL cevre birimi suruculeri, donanimsiz uctan uca simulator ve birim test paketini iceren yangin algilama ve alarm kontrol sistemidir.

## Sistem Ozeti ve Mimari Kararlar

Sistem iki katmanli olarak tasarlanmistir:

1. **Donanimdan Bagimsiz Is Mantigi (`Core/Inc/fire_alarm.h`, `Core/Src/fire_alarm.c`)**:
   - Herhangi bir STM32 HAL basligina ve `<stdio.h>` kutuphanesine bagimli olmayan, dinamik bellek (`malloc`/`free`) ve kayan nokta (`float`/`double`) kullanmayan saf C11 durum makinesidir.
   - Telemetri dizgesi sifir `<stdio.h>` kullanan sinirli tamsayi formatlayicisi ile uretilir; tampon tasmasi/kirpilmasi durumunda `-1` doner ve `-0.9 C .. -0.1 C` araliginda eksi isaretini korur.
   - `fire_alarm_state_t` durumlari yuksek Hamming mesafeli sabitlerle kodlanmistir (`NORMAL = 0x5A`, `ALARM = 0xA5`, `FAULT = 0x3C`); bozuk durum tespiti halinde sistem guvenli sekilde `FIRE_STATE_FAULT` durumuna gecer.
   - `board_config.h` sayisal sabitleri (ADC live-zero sinirlari, duman mV araligi, telemetri tampon boyutu ve TIM2 1 Hz bolme hesabi) C11 `_Static_assert` ile derleme zamaninda dogrulanir.
   - Ayni kaynak dosya (`fire_alarm.c`) hem hedef mikrodenetleyicide hem de bilgisayar uzerindeki birim test ve simulasyon hedeflerinde degisiklik olmadan derlenir.
2. **STM32F4 HAL Surucu ve Kesme Katmani (`Core/Src/main.c`, `Core/Src/stm32f4xx_it.c`, `Core/Src/stm32f4xx_hal_msp.c`)**:
   - `SYSCLK = 84 MHz` ic osilator (`HSI = 16 MHz`, `PLLM = 16`, `PLLN = 336`, `PLLP = 4`, `AHB = /1`, `APB1 = /2`, `APB2 = /1`) ile yapilandirilmistir; bu sayede STM32F407 ve STM32F446 kartlarinda harici kristal farkliliklarindan bagimsiz ayni saat agaci elde edilir.
   - `TIM2` Update Interrupt (`HAL_TIM_PeriodElapsedCallback`) ve `PC13` EXTI dusen kenar kesmesi (`HAL_GPIO_EXTI_Callback`) icinde yalnizca `volatile` bayraklar set edilir. ADC okuma, durum makinesi degerlendirmesi, GPIO guncelleme ve tek cagrili sinirli `UART_SendBytes()` telemetri gonderimi ana `while (1)` dongusunde yurutulur.
   - Reset butonu icin `HAL_GetTick()` uzerinden 50 ms isaretsiz tasma guvenli ark onleme (debounce) uygulanir; gecerli tetiklemede `EXTI15_10_IRQn` kesmesi maskelenir ve 50 ms dolunca ana dongude bekleyen EXTI/NVIC bayraklari temizlenerek yeniden etkinlestirilir. `SysTick_IRQn` onceligi `0` olarak sabitlenir ve `EXTI15_10_IRQn` ancak `fire_alarm_init()` ve `Outputs_Apply()` sonrasinda acilir.
   - Ana `while (1)` dongusu bekleyen kesme bayragi olmadiginda kesme guvenli `__disable_irq() / __DSB() / __WFI() / __enable_irq()` blogu ile Sleep moduna girerek bosta guc tuketimini azaltir.
   - `USART2` yalnizca gonderim (`UART_MODE_TX`) modunda, `PA2` dusuk slew-rate (`GPIO_SPEED_FREQ_LOW`) ile calisir; `PA3` kullanilmaz.
   - `Error_Handler()` ve 5 Cortex-M hata isleyicisi (`NMI`, `HardFault`, `MemManage`, `BusFault`, `UsageFault`), dogrudan register erisimiyle `GPIOB` saatini acip `PB2` (`FAULT_LED`) cikisini yuksek yapan ortak `Fault_Trap()` fonksiyonunu cagirir.
   - Tek sensor arizasi saglam sensoru kor etmez: en az bir sensor gecerliyse yangin esigi degerlendirilmeye devam eder ve 3 ardisik olcumde `ALARM` olusur. Yalnizca ADC okuma hatasi veya her iki sensorun birden arizali olmasi durumunda algilama durur ve `streak = 0` olur.
   - `ALARM` durumu kilitlidir (latched) ve `FAULT` durumuna gore onceliklidir. Reset mekanizmasi fail-closed calisir: `NULL` girdi, ADC hatasi veya her iki sensorun birden arizali olmasi (toplam korluk) durumunda alarm susturulmaz (`FIRE_RESET_REJECTED_CONDITION_ACTIVE`). En az bir saglam sensor esik altindayken digeri arizaliysa reset sonrasi `FAULT` durumuna gecilir; tum kosullar ve arizalar temizse `NORMAL` durumuna donulur.

## Proje Klasor Yapisi

```text
.
├── .github/
│   └── workflows/
│       └── ci.yml               # GitHub Actions CI is akisi (make test ve make sim dogrulamasi)
├── Core/
│   ├── Inc/
│   │   ├── board_config.h       # Pin makrolari, ADC, esik, TIM2 ve debounce sabitleri
│   │   ├── fire_alarm.h         # Saf C11 FSM, ariza maskesi ve telemetri arayuzu
│   │   ├── main.h               # HAL/SIMULATION_MODE baslik koprusu ve Fault_Trap bildirimi
│   │   └── stm32f4xx_it.h       # Kesme isleyici bildirimleri
│   └── Src/
│       ├── fire_alarm.c         # Saf C11 donusum, hata tespiti, FSM, reset ve sifir-stdio formatlayici
│       ├── main.c               # HAL baslatma, EXTI maskeleme, __WFI() ana dongusu ve Fault_Trap
│       ├── stm32f4xx_hal_msp.c  # ADC1, TIM2, USART2 (TX-only) GPIO ve NVIC MSP yapilandirmasi
│       └── stm32f4xx_it.c       # Fault_Trap yonlendirmeleri, SysTick, TIM2 ve EXTI15_10 IRQ
├── Sim/
│   └── sim_main.c               # 13 adimlik uctan uca donanimsiz senaryo simulatoru
├── Tests/
│   └── test_fire_alarm.c        # Sinir deger, guvenlik ve FSM gecis birim test paketi
├── Makefile                     # Paylasimli fire_alarm.o ile make test, make sim, make clean
├── .gitignore
├── LICENSE                      # Telif hakki ve kullanim kosullari (All Rights Reserved)
└── README.md
```

## Pin ve Cevre Birimi Tablosu

| Pin  | Cevre Birimi / Mod                  | Yon    | Islev                                             |
|------|-------------------------------------|--------|---------------------------------------------------|
| PA0  | ADC1_IN0 (Analog, No Pull)          | Giris  | Duman sensoru analog girisi (0-3.3 V, 12-bit)     |
| PA1  | ADC1_IN1 (Analog, No Pull)          | Giris  | TMP36 sicaklik sensoru analog girisi (12-bit)     |
| PA2  | USART2_TX (AF7, Push-Pull, Low Spd) | Cikis  | UART telemetri gonderimi (115200 bps, 8N1, TX-only)|
| PA3  | Kullanilmiyor (Analog / High-Z)     | -      | Kullanilmiyor (USART2 yalnizca TX modunda)        |
| PB0  | GPIO Output (Push-Pull, Low)        | Cikis  | Alarm LED (`HIGH` = ALARM aktif)                  |
| PB1  | GPIO Output (Push-Pull, Low)        | Cikis  | Buzzer (`HIGH` = ALARM aktif)                     |
| PB2  | GPIO Output (Push-Pull, Low)        | Cikis  | Fault LED (`HIGH` = sensor/ADC ariza veya Fault_Trap)|
| PC13 | EXTI13 (Falling Edge, Pull-Up)      | Giris  | Harici Reset butonu (50 ms debounce + EXTI maske) |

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
                 tek/cift sensor arizasi veya bozuk durum
                 (cift ariza / ADC hatasi: streak = 0;
                  tek arizada saglam sensor esik ustuyse streak++)
               +----------------------------------------------------+
               |                                                    v
         +------------+                                      +-----------+
   +---->|   NORMAL   |<-------------------------------------|   FAULT   |
   |     | (0x5A)     |   tum sensorler gecerli araliga      | (0x3C)    |
   |     | LED=0 BUZ=0|   dondu (fault_mask == 0x00)         | LED=0     |
   |     | FLT=0      |                                      | BUZ=0     |
   |     +------------+                                      | FLT=1     |
   |       ^  |  |                                           +-----------+
   |       |  |  +--- esik asildi (1/3, 2/3): streak++         |     ^
   |       +--+       esik alti: streak = 0                    |     |
   |          |                                                |     |
   |          | esik asildi (3/3 ardisik)       tek arizada    |     |
   |          | (saglam sensorle 3/3 dahil)     saglam sensor  |     |
   |          v                                 3/3 asildi     |     |
   |     +------------+ <--------------------------------------+     |
   |     |   ALARM    |<---+  Reset yok / yangin suruyor /           |
   |     | (0xA5)     |----+  toplam korluk (fail-closed reset)      |
   |     | (KILITLI)  |       (sensor arizasi olsa bile ALARM        |
   |     | LED=1 BUZ=1|        aktif kalir, FLT=1 olur)              |
   |     | FLT=ariza  |----------------------------------------------+
   |     +------------+  Reset + en az 1 saglam sensor esik alti + fault_mask != 0x00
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

Beklenen sonuc: 12/12 test grubunun tamamindan `[PASS]` ve 0 derleyici uyarisi.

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

## STM32CubeIDE Entegrasyon Adimlari

1. STM32CubeIDE uzerinde hedef MCU olarak **STM32F407** veya **STM32F446** secilerek bos bir STM32F4 HAL projesi olusturulur (`SYSCLK = 84 MHz`, dahili 16 MHz HSI kaynakli).
2. Bu depodaki `Core/Inc/` (`board_config.h`, `fire_alarm.h`, `main.h`, `stm32f4xx_it.h`) ve `Core/Src/` (`fire_alarm.c`, `main.c`, `stm32f4xx_hal_msp.c`, `stm32f4xx_it.c`) dosyalari projenin ilgili klasorlerine yerlestirilir ve `Core/Inc` dizini derleyici include yoluna eklenir (`SIMULATION_MODE` tanimlanmamalidir).
3. `stm32f4xx_hal_conf.h` dosyasinda `HAL_ADC_MODULE_ENABLED`, `HAL_TIM_MODULE_ENABLED`, `HAL_UART_MODULE_ENABLED` ve `HAL_GPIO_MODULE_ENABLED` modullerinin (temel `RCC`, `PWR`, `CORTEX` ve `FLASH` modulleriyle birlikte) etkin oldugu dogrulanir.
4. `stm32f4xx_hal_conf.h` icinde `TICK_INT_PRIORITY` degeri `0U` olarak ayarlanir (`main.c` icindeki `HAL_NVIC_SetPriority(SysTick_IRQn, 0U, 0U)` ile uyumlu olacak sekilde), boylece `HAL_GetTick()` tabanli zaman asimi ve debounce kontrolleri kesme onceligi cakismasi yasamaz.
5. Proje C11 standardi (`-std=c11`, `fire_alarm.c` icindeki `_Static_assert` kontrolleri icin) ile derlenip karta yuklenir; `PA2` (`USART2_TX`, 115200 bps, 8N1) uzerinden seri telemetri ciktisi izlenir.

## Uretim Ortami Icin Ileri Seviye Notlar

- **Donanimsal Watchdog (IWDG)**: Ana dongu veya cevre birimi kilitlenmelerine karsi bagimsiz saatli `IWDG` (Independent Watchdog) etkinlestirilmeli, yalnizca saglikli ana dongu turlarinda beslenmeli ve reset kaynagi (`RCC_CSR`) acilista raporlanmalidir.
- **Non-Blocking UART DMA TX Tamponlamasi**: Mevcut sinirli blocking `HAL_UART_Transmit()` cagrisi yerine halka tampon (ring buffer) destekli `USART2` DMA TX hattina gecilerek seri port aktariminin ana dongu determinizmini etkilemesi onlenmelidir.
- **Analog Gurultu Filtreleme ve Histerezis**: Saha kosullarindaki EMI/RFI ve sensor dalgalanmalarina karsi donanimsal RC alcak geciren filtreye ek olarak yazilimda coklu ADC ornekleme (moving average / oversampling) ve alarm esiklerinde histerezis (olu bant) uygulanmalidir.
- **Kalici Ariza/Olay Gunlugu ve Guc Izleme**: Alarm ve ariza gecmisi dahili Flash veya harici EEPROM uzerinde CRC korumali olarak saklanmali, dusuk gerilim tespit mekanizmalari (BOR / PVD) ile guvenli guc gecisleri saglanmalidir.

## Lisans ve Telif Hakki

Bu proje ve ilgili dokumantasyon, yalnizca teknik degerlendirme ve portfolyo incelemesi amaciyla paylasilmaktadir; detaylar icin [LICENSE](LICENSE) dosyasina bakiniz. Telif hakki sahibinin onceden alinmis yazili izni olmadan ticari veya uretim ortaminda kullanimi, kopyalanmasi veya dagitilmasi yasaktir.
