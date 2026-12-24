# creek-woa — Windows 11 ARM64 for Redmi 15 4G (`creek` / Qualcomm SM6225)

Порт **Windows 11 ARM64** на смартфон **Xiaomi Redmi 15 4G** (`creek`, платформа **Qualcomm SM6225 / Khaje**) на базе **Mu-Silicium UEFI** и драйверов ядра KMDF/WDDM.

---

## Статус компонентов (Hardware Support Matrix)

| Компонент | Драйвер / Модуль | Статус | Подробности и примечания |
| :--- | :--- | :---: | :--- |
| **Загрузка UEFI (Boot v4)** | `Mu-Silicium` (`uefi/`) | **Работает** | Загрузка с `boot_b` (упаковка в Android Boot Image v4 через `uefi/mu_v4pack.sh`). Dual-boot с Android на слоте A. |
| **Рабочий стол Windows 11** | `creek-unattend.xml` + `TopazDisplay` | **Работает** | Штатное прохождение OOBE и загрузка рабочего стола Windows 11 ARM64 (`22621+`). |
| **Экран и фреймбуфер** | `TopazDisplay.sys` (`0x5C000000`) | **Работает** | Разрешение **`1080 × 2340`** (`XRGB8888`). Гашение экрана отключено (`VIDEOIDLE=0`). |
| **Подсветка экрана** | `TopazBacklight.sys` | **Работает** | Управление яркостью дисплея через `DSI0` (`0x05E94000`). |
| **Частоты CPU (Kryo 265)** | `TopazCpu.sys` (`0x0F521000` / `0x0F523000`) | **Работает** | Разблокировка частот: кластер `Silver` до **1900 МГц**, кластер `Gold` до **2803 МГц** (`C:	opaz\cpu.max`). |
| **Питание SoC и шины** | `TopazRpm.sys` (`0x045F0000` GLINK) | **Работает** | Подтверждено по логам: `IPA 100 MHz`, рельса `CX level 0x1a0`, шина памяти `BIMC 3125 MHz` (`rpm.on` + `rpm.gpu`). |
| **USB Host / OTG (5V VBUS)** | `CreekOtg.sys` (`SC6601` / `SC660x` / `GPIO 66`) | **В тестировании** | Скомпилирован и подписан. Включает 5V VBUS boost (`SC6601 @ 0x63`, reg `0x3C=0x01`), Type-C TCPC (`0x62`) и D+/D- mux (`GPIO 66=0`). Лог: `C:\CreekOtg.log`. |
| **Физические кнопки** | `TopazButtons.sys` + `vhf` | **В тестировании** | Требует фильтра `UpperFilters = vhf` в реестре устройства (`Power`, `Vol+`, `Vol-`). |
| **Тачскрин (Omnivision TD4376)** | `CreekTouch.sys` (`QUP0_SE2` SPI) | **В разработке** | Написан и скомпилирован под SPI `0x04A88000` + `GPIO 86` Reset (`omnivision_hdl_firmware.img`). Требует `UpperFilters = vhf` и отладки по `C:\CreekTouch.log`. |
| **3D-графика (Adreno 610v2)** | `TopazGpuW.sys` + Mesa `topazgpu_d3d10.dll` | **Частично** | Адрес `ZAP_REGION` пропатчен под `creek` (**`0x55A15000`**), прошивки `a610_zap.*` и `a630_sqe.fw` проверены. Дисплейный конвейер `disp.c` требует адаптации высоты с `2400` (`topaz`) на `2340` (`creek`). |
| **Wi-Fi (WCN3990)** | `TopazWifi.sys` (`0x0C800000`) | **Не проверено** | Исходники есть в `drivers/TopazWifi`, требуется перенос прошивок `wlanmdsp.mbn`. |
| **Звук / Динамик** | `TopazAudio.sys` + `TopazSpeaker.sys` | **Не проверено** | Исходники есть в репозитории, требуется адаптация под ADSP и кодек `creek`. |
| **Батарея, Модем, Камера, BT** | — | **Не работает** | В `creek` используется контроллер заряда Southchip `SC6601` вместо `bq2589x`; модем, камера и BT не портировались. |

---

## Аппаратные отличия Redmi 15 4G (`creek`) от Redmi Note 12 4G (`topaz`)

1. **Разрешение экрана:** `1080 × 2340` (у `topaz` — `1080 × 2400`).
2. **Память Zap-Shader GPU (`pil_gpu_mem`):** физический адрес **`0x55A15000`** (у `topaz` — `0x55B15000`).
3. **Тачскрин:** **Omnivision TD4376** по шине **SPI** (`QUP0_SE2` @ `0x04A88000`, `GPIO 86` Reset). Запись в TLMM-регистры `GPIO 71` и `GPIO 105` из Windows запрещена (защита XPU/TZ -> BSOD).
4. **Зарядка и USB OTG:** контроллер **Southchip SC6601** (I2C `QUP0_SE1` @ `0x04A84000`, адреса `0x61`, `0x62` TCPC, `0x63` Charger/OTG boost `reg 0x3C = 0x01`) + мультиплексор `GPIO 66` (`LOW` = SoC) + `FSA4480` (`0x42`).
5. **Частоты CPU (`qcom,cpufreq-hw`):** таблица `d1 gold` (`0x0F523000`) поддерживает ступени вплоть до **`2803 МГц`** (924 mV).

---

## Пошаговая инструкция по установке Windows 11 ARM64 на Redmi 15 4G (`creek`)

### Что понадобится заранее
1. **Разблокированный загрузчик (Bootloader)** и **OrangeFox Recovery** на слоте **A**.
2. **Образ Windows 11 ARM64** (`.iso`, сборка `22621` или новее, с файлом `sources/install.wim`).
3. **Собранный UEFI образ** (`creek-uefi-v4.img`) и **драйверы** (`TopazDisplay.sys`, `TopazBacklight.sys`, `TopazCpu.sys`, `TopazRpm.sys`, `TopazButtons.sys`, `CreekOtg.sys`).
4. ПК с Linux (`android-tools`, `wimlib`, `ntfs-3g`, `dosfstools`, `python-hivex`).

### Этап 1. Разметка накопителя UFS под Windows (один раз в OrangeFox)
1. Загрузите телефон в **OrangeFox Recovery** (`fastboot reboot recovery`).
2. Через `adb shell` запустите `parted /dev/block/sda` и уменьшите раздел `userdata` (`sda20`), создав два новых раздела в конце диска: **ESP** (FAT32, 500 МБ) и **Windows** (NTFS, от 22 ГБ и выше):
   ```bash
   adb shell
   parted /dev/block/sda
   print free
   resizepart 20 50GB
   mkpart esp fat32 50GB 50.5GB
   set 21 esp on
   mkpart win ntfs 50.5GB 125GB
   quit
   ```
3. Отформатируйте созданные разделы:
   ```bash
   mkfs.fat -F32 -s1 /dev/block/sda21
   mkfs.ntfs -f -L Windows /dev/block/sda22
   ```

### Этап 2. Подготовка образа Windows 11 и интеграция драйверов на ПК
1. Создайте файл образа с **4K-секторами** (`-s 4096` — обязательно для UFS) и разверните в него `install.wim`:
   ```bash
   truncate -s 22G creek_win.img
   mkfs.ntfs -F -f -s 4096 -L Windows creek_win.img
   wimapply install.wim 1 creek_win.img
   ```
2. Смонтируйте образ и скопируйте файл автоматической настройки OOBE (`tools/creek-unattend.xml`):
   ```bash
   mkdir -p /tmp/mnt_win
   sudo mount -o loop creek_win.img /tmp/mnt_win
   sudo mkdir -p /tmp/mnt_win/Windows/Panther /tmp/mnt_win/topaz
   sudo cp tools/creek-unattend.xml /tmp/mnt_win/Windows/Panther/unattend.xml
   ```
3. Скопируйте собранные драйверы в `Windows/System32/drivers/` и создайте файлы-флаги:
   ```bash
   sudo cp built_drivers/*.sys /tmp/mnt_win/Windows/System32/drivers/
   sudo touch /tmp/mnt_win/topaz/rpm.on /tmp/mnt_win/topaz/rpm.gpu /tmp/mnt_win/topaz/otg.force
   # Опционально для максимальной частоты CPU 2803 МГц (увеличивает нагрев):
   # sudo touch /tmp/mnt_win/topaz/cpu.max
   ```
4. Зарегистрируйте службы драйверов в кусте `SYSTEM` и отключите гашение экрана:
   ```bash
   sudo python3 tools/setup_creek_registry.py /tmp/mnt_win/Windows/System32/config/SYSTEM
   sync
   sudo umount /tmp/mnt_win
   ```

### Этап 3. Прошивка Windows, настройка ESP и запуск UEFI
1. Переведите телефон в **OrangeFox Recovery** и запишите образ в раздел Windows (`/dev/block/sda22`):
   ```bash
   adb push creek_win.img /dev/block/sda22
   adb shell sync
   ```
2. На разделе **ESP** (`/dev/block/sda21`) разместите загрузчик `EFI/Boot/bootaa64.efi` (`bootmgfw.efi`) и хранилище `EFI/Microsoft/Boot/BCD` с включённым тестовым режимом подписи драйверов (`testsigning on`, `nointegritychecks on`).
3. Перезагрузите телефон в `fastboot`, прошейте собранный образ UEFI **`Mu-Silicium`** в слот **`boot_b`** и переключите активный слот:
   ```bash
   fastboot flash boot_b creek-uefi-v4.img
   fastboot set_active b
   fastboot reboot
   ```
4. При первом запуске Windows 11 сама выполнит установку устройств и сценарий `unattend.xml` (занимает 2–4 минуты с одной плановой перезагрузкой), после чего откроет рабочий стол.

### Переключение между Android и Windows (Dual-Boot)
* **Возврат в Android / Recovery:** зажмите **Питание + Громкость Вниз** до входа в `fastboot`, затем выполните:
  ```bash
  fastboot set_active a
  fastboot reboot          # загрузка в Android
  # или:
  fastboot reboot recovery # загрузка в OrangeFox Recovery
  ```
* **Запуск Windows:** в `fastboot` выполните `fastboot set_active b && fastboot reboot`.

---



Важное уточнение: Запускаеться только система и рабочий стол,инструкцию не как проверить не могу,так что прошу чтоб вы проверили на всякий случий,порт основан на Redmi note 12 4g от MakrSas,данный порт часто будет обновляться если чтото будет,работает только вход на главный экран(рабочий стол) запуск системы,разгон проца с 0.3MHz до базовой частоты процессора,работает RPM


Для поддержки и на подписку клода: UQCLBITzmoI-3Ayt07oev0P5v0prrDwFuoLvWZ43iNYBGu9Z TON/GRAM

## Благодарности и лицензия
* Базовая архитектура UEFI и драйверов платформы SM6225: [MakrSas/topaz-woa](https://github.com) и [Project-Silicium/Mu-Silicium](https://github.com).
* Адаптация под Redmi 15 4G (`creek`), карта памяти, драйверы `CreekOtg` и `CreekTouch`: `allahhh228`.
