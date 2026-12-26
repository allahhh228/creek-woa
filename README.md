# creek-woa — Windows 11 ARM64 для Redmi 15 4G (creek / Qualcomm SM6225)

> **Порт больше не разрабатывается активно.** Автор вложил в него много сил
> и времени и останавливается здесь — продолжать физически нет ресурса.
> Репозиторий и этот README оставлены в текущем виде как основа: если
> кто-то захочет — он может забрать проект и довести до конца. Ниже —
> максимально подробное описание того, что уже сделано, что работает
> частично, и с чего продолжать. если что данный readme.md создал claude могут иметься ошибки

Порт Windows 11 ARM64 на смартфон Xiaomi Redmi 15 4G (creek, платформа
Qualcomm SM6225 / Khaje) на базе Mu-Silicium UEFI и драйверов ядра
KMDF/WDDM. В основе — архитектура
[MakrSas/topaz-woa](https://github.com/MakrSas/topaz-woa) (донор: Redmi
Note 12 4G, topaz/tapas, тот же SoC) и UEFI
[Project-Silicium/Mu-Silicium](https://github.com/project-topaz/Mu-Silicium).

**Запускается Windows и рабочий стол** (вход на главный экран), работает
Wi-Fi, работает разгон процессора с ~0.3 МГц до базовой частоты, работает
RPM, читается реальная батарея. Тачскрина и кнопок пока нет, поэтому
управлять системой приходится удалённо (см. раздел про RustDesk ниже).
Остальное — частично или не проверено, см. таблицу ниже.

---

## Статус компонентов (Hardware Support Matrix)

| Компонент | Драйвер / модуль | Статус | Подробности и примечания |
|---|---|---|---|
| Загрузка UEFI (Boot v4) | Mu-Silicium (`uefi/`) | ✅ Работает | Загрузка с `boot_b` (упаковка в Android Boot Image v4 через `uefi/mu_v4pack.sh`). Dual-boot с Android на слоте A. |
| Рабочий стол Windows 11 | `creek-unattend.xml` + `TopazDisplay` | ✅ Работает | Штатное прохождение OOBE и загрузка рабочего стола Windows 11 ARM64 (сборка **22621 или новее, но не 24H2/26100+** — см. ниже про ARMv8.1). |
| Экран и фреймбуфер | `TopazDisplay.sys` (`0x5C000000`) | ✅ Работает | Разрешение 1080×2340 (XRGB8888). Гашение экрана отключено (`VIDEOIDLE=0`). |
| Подсветка экрана | `TopazBacklight.sys` | ✅ Работает | Управление яркостью дисплея через DSI0 (`0x05E94000`). |
| Частоты CPU (Kryo 265) | `TopazCpu.sys` (`0x0F521000` / `0x0F523000`) | ✅ Работает | Разблокировка частот: кластер Silver до 1900 МГц, кластер Gold до 2803 МГц (флаг `C:\topaz\cpu.max`). |
| Питание SoC и шины | `TopazRpm.sys` (`0x045F0000`, GLINK) | ✅ Работает | Подтверждено по логам: IPA 100 МГц, рельса CX level `0x1a0`, шина памяти BIMC 3125 МГц (флаги `rpm.on` + `rpm.gpu`). |
| USB Host / OTG (5V VBUS) | `CreekOtg.sys` (SC6601 / SC660x / GPIO 66) | ❌ Не работает | Скомпилирован и подписан. Включает 5V VBUS boost (SC6601 @ `0x63`, reg `0x3C=0x01`), Type-C TCPC (`0x62`) и D+/D- mux (GPIO 66 = 0). Лог: `C:\CreekOtg.log`. |
| Физические кнопки | `TopazButtons.sys` + vhf | ❌ Не работает | Требует фильтра `UpperFilters = vhf` в реестре устройства (Power, Vol+, Vol-). |
| Тачскрин (Omnivision TD4376) | `CreekTouch.sys` (QUP0_SE2 SPI) | ❌ Не работает | Написан и скомпилирован под SPI `0x04A88000` + GPIO 86 Reset (`omnivision_hdl_firmware.img`). Требует `UpperFilters = vhf` и отладки по `C:\CreekTouch.log`. |
| 3D-графика (Adreno 610v2) | `TopazGpuW.sys` + Mesa `topazgpu_d3d10.dll` | 🟡 Частично | Адрес `ZAP_REGION` пропатчен под creek (`0x55A15000`), прошивки `a610_zap.*` и `a630_sqe.fw` проверены. Дисплейный конвейер `disp.c` требует адаптации высоты с 2400 (topaz) на 2340 (creek). |
| Wi-Fi (WCN3990) | `TopazWifi.sys` (`0x0C800000`) | ✅ Работает | Подтверждено на реальном устройстве: подключение к сети и работа по Wi-Fi после переноса прошивок `wlanmdsp.mbn`. |
| Батарея / топливомер | `CreekBattery.sys` (BQ28Z610 @ I2C `0x55`) | ✅ Работает (~90%) | Собран, подписан, при старте читает реальные данные: ёмкость, напряжение, температуру, циклы и % заряда с TI BQ28Z610, плюс статус SC6601 @ `0x61`. Осталось добавить общую блокировку шины QUP0_SE1 с `CreekOtg`, чтобы они не мешали друг другу при параллельных опросах. |
| Звук / динамик | `TopazAudio.sys` + `TopazSpeaker.sys` | 🟡 Частично | Звуковая карта (ACX, 48 кГц/16 бит/стерео) создаётся без ошибок, усилитель `sia8150` на I2C `0x2A` отвечает. Не подтверждён реальный вывод звука на динамик в пользовательской сессии. |
| Модем / ADSP | — | 🟡 Частично | Базовая инициализация есть: аутентификация MPSS/ADSP через TrustZone PAS проходит, GLINK/QRTR поднимается (APM SPF state = READY). Сетевой адаптер RIL/MBIM для мобильного интернета не настраивался. |
| Удалённое управление (без тача) | RustDesk (portable `.exe`) | ✅ Работает | Пока тач и кнопки не готовы — единственный способ взаимодействовать с рабочим столом. Запускается без установки и без прав UAC по локальному Wi-Fi. Главный барьер — диалоги UAC: нажать «Да» нечем, поэтому UAC лучше отключать заранее, офлайн, правкой куста `SOFTWARE` (см. раздел установки). |
| Камера, сканер отпечатков, NFC, датчики, ИК-порт | — | ❌ Не работает | Не портировались вообще. |

---

## Аппаратные отличия Redmi 15 4G (creek) от Redmi Note 12 4G (topaz)

- **Разрешение экрана**: 1080×2340 (у topaz — 1080×2400).
- **Память Zap-Shader GPU** (`pil_gpu_mem`): физический адрес `0x55A15000`
  (у topaz — `0x55B15000`).
- **Тачскрин**: Omnivision TD4376 по шине SPI (QUP0_SE2 @ `0x04A88000`,
  GPIO 86 Reset). Запись в TLMM-регистры GPIO 71 и GPIO 105 из Windows
  запрещена (защита XPU/TZ → BSOD).
- **Зарядка и USB OTG**: контроллер Southchip SC6601 (I2C QUP0_SE1 @
  `0x04A84000`, адреса `0x61`, `0x62` TCPC, `0x63` Charger/OTG boost reg
  `0x3C = 0x01`) + мультиплексор GPIO 66 (LOW = SoC) + FSA4480 (`0x42`).
- **Частоты CPU** (`qcom,cpufreq-hw`): таблица d1 gold (`0x0F523000`)
  поддерживает ступени вплоть до 2803 МГц (924 мВ).
- SoC лишён **ARMv8.1 LSE atomics** — поэтому для Windows годится только
  сборка **22621/22631**; 24H2 и новее (26100+) не загрузится в принципе,
  это не баг порта, а ограничение железа.

---

## Пошаговая инструкция по установке Windows 11 ARM64 на Redmi 15 4G (creek)

### Что понадобится заранее

- Разблокированный загрузчик (Bootloader) и OrangeFox Recovery на слоте A.
- Образ Windows 11 ARM64 (.iso, сборка **22621 или 22631**, с файлом
  `sources/install.wim`).
- Собранный UEFI-образ (`creek-uefi-v4.img`) и драйверы (`TopazDisplay.sys`,
  `TopazBacklight.sys`, `TopazCpu.sys`, `TopazRpm.sys`, `TopazButtons.sys`,
  `CreekOtg.sys`).
- ПК с Linux (`android-tools`, `wimlib`, `ntfs-3g`, `dosfstools`,
  `python-hivex`).

### Этап 1. Разметка накопителя UFS под Windows (один раз, в OrangeFox)

1. Загрузите телефон в OrangeFox Recovery (`fastboot reboot recovery`).
2. Через `adb shell` запустите `parted /dev/block/sda` и уменьшите раздел
   `userdata` (`sda20`), создав два новых раздела в конце диска: ESP
   (FAT32, 500 МБ) и Windows (NTFS, от 22 ГБ и выше):

   ```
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

   ```
   mkfs.fat -F32 -s1 /dev/block/sda21
   mkfs.ntfs -f -L Windows /dev/block/sda22
   ```

### Этап 2. Подготовка образа Windows 11 и интеграция драйверов на ПК

1. Создайте файл образа с 4K-секторами (`-s 4096` — обязательно для UFS) и
   разверните в него `install.wim`:

   ```
   truncate -s 22G creek_win.img
   mkfs.ntfs -F -f -s 4096 -L Windows creek_win.img
   wimapply install.wim 1 creek_win.img
   ```

   > Известная проблема: если позже увеличивать раздел под Windows за
   > пределы исходных 22 ГБ (например, расширили `sda22` до 75 ГБ), сама
   > NTFS-файловая система нужно расширять отдельно (`ntfsresize` /
   > `Resize-Partition` из Windows). На одном из тестовых экземпляров при
   > этом `ntfsresize` обнаружил повреждённые записи MFT и отказался
   > расширять том без предварительного `chkdsk /f` с правами
   > администратора из-под самой Windows. Если планируете расширять диск —
   > делайте `chkdsk /f` сразу после первого успешного входа в систему, не
   > откладывая.

2. Смонтируйте образ и скопируйте файл автоматической настройки OOBE
   (`tools/creek-unattend.xml`):

   ```
   mkdir -p /tmp/mnt_win
   sudo mount -o loop creek_win.img /tmp/mnt_win
   sudo mkdir -p /tmp/mnt_win/Windows/Panther /tmp/mnt_win/topaz
   sudo cp tools/creek-unattend.xml /tmp/mnt_win/Windows/Panther/unattend.xml
   ```

3. Скопируйте собранные драйверы в `Windows/System32/drivers/` и создайте
   файлы-флаги:

   ```
   sudo cp built_drivers/*.sys /tmp/mnt_win/Windows/System32/drivers/
   sudo touch /tmp/mnt_win/topaz/rpm.on /tmp/mnt_win/topaz/rpm.gpu /tmp/mnt_win/topaz/otg.force
   # Опционально для максимальной частоты CPU 2803 МГц (увеличивает нагрев):
   # sudo touch /tmp/mnt_win/topaz/cpu.max
   ```

4. Зарегистрируйте службы драйверов в кусте `SYSTEM` и отключите гашение
   экрана:

   ```
   sudo python3 tools/setup_creek_registry.py /tmp/mnt_win/Windows/System32/config/SYSTEM
   sync
   sudo umount /tmp/mnt_win
   ```

### Этап 2.5. Что делать, если после заливки с `unattend.xml` всё равно не доходит до рабочего стола

`unattend.xml` (Этап 2, шаг 2) — основной и реально рабочий способ залить
Windows и провести OOBE автоматически, именно так система и разворачивается
в этом порте. Но в процессе бывали случаи, когда он не дожимал всё сам до
конца (например, зависание конкретно на входе в пользователя уже после
установки, а не на самом OOBE) — тогда помогала **точечная донастройка
кустов реестра и BCD напрямую, офлайн, из OrangeFox**, уже поверх
залитого unattend-образа, без переустановки:

1. После записи образа на `/dev/block/sda22` (Этап 3, шаг 1) смонтируйте
   раздел Windows на запись из OrangeFox (системных утилит NTFS в OrangeFox
   нет — нужны статически собранные под aarch64-musl `ntfs-3g` / `ntfsfix`
   из пакета `ntfs-3g-progs` Alpine):

   ```
   adb shell '/data/local/tmp/ld-musl-aarch64.so.1 --library-path /data/local/tmp:/data/local/tmp/ntfs_libs /data/local/tmp/ntfsfix /dev/block/sda22'
   adb shell 'mkdir -p /data/local/tmp/win && /data/local/tmp/ld-musl-aarch64.so.1 --library-path /data/local/tmp:/data/local/tmp/ntfs_libs /data/local/tmp/ntfs-3g /dev/block/sda22 /data/local/tmp/win && echo WIN_MOUNTED_RW'
   ```

2. Заберите куст `SYSTEM`, пропишите в нём автозапуск нужного сценария
   (создание локального администратора, `AutoAdminLogon`, установка
   Wi-Fi) через `hivex` (Python) и залейте куст обратно:

   ```python
   import hivex
   h = hivex.Hivex("/tmp/SYSTEM", write=True)
   # пример: временная подмена ImagePath штатной службы (Start=2, LocalSystem)
   # на свой .cmd-сценарий, который создаст пользователя и выставит автологин,
   # а в конце вернёт штатный ImagePath обратно.
   ...
   h.commit("/tmp/SYSTEM.out")
   ```

   Такой приём уже использовался для первичной настройки и несколько раз
   выручал, когда штатный OOBE подвисал без тача.

3. Для диагностики зависаний на этапе `Windows Boot Manager → winload.efi →
   ntoskrnl.exe` правьте куст `BCD` тем же `hivex`: включайте
   `DisplayBootMenu` / `Timeout`, при необходимости
   `hypervisorlaunchtype=Off` и `nointegritychecks=1` в объекте загрузчика
   — это стандартные элементы BCD, не специфичные для creek, но полезные
   именно на этом этапе порта.

4. **Для отключения UAC** (нужно для удалённого управления через RustDesk,
   пока нет тача и кнопок) правьте куст `SOFTWARE` офлайн тем же способом:
   `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System` →
   `EnableLUA = 0`, `ConsentPromptBehaviorAdmin = 0`. Это надёжнее, чем
   пытаться отключить UAC уже из-под загруженной Windows без прав
   администратора (замкнутый круг: без прав нельзя выключить UAC, а без
   выключенного UAC нет прав).

5. После правки куста — отмонтируйте раздел и перезагружайтесь в слот B:

   ```
   adb shell 'sync; umount /data/local/tmp/win && echo UNMOUNTED_OK'
   adb reboot bootloader
   fastboot set_active b
   fastboot reboot
   ```

### Этап 3. Прошивка Windows, настройка ESP и запуск UEFI

1. Переведите телефон в OrangeFox Recovery и запишите образ в раздел
   Windows (`/dev/block/sda22`):

   ```
   adb push creek_win.img /dev/block/sda22
   adb shell sync
   ```

2. На разделе ESP (`/dev/block/sda21`) разместите загрузчик
   `EFI/Boot/bootaa64.efi` (`bootmgfw.efi`) и хранилище
   `EFI/Microsoft/Boot/BCD` с включённым тестовым режимом подписи
   драйверов (`testsigning on`, `nointegritychecks on`).

3. Перезагрузите телефон в fastboot, прошейте собранный образ UEFI
   Mu-Silicium в слот `boot_b` и переключите активный слот:

   ```
   fastboot flash boot_b creek-uefi-v4.img
   fastboot set_active b
   fastboot reboot
   ```

4. При первом запуске Windows 11 сама выполнит установку устройств и
   сценарий `unattend.xml` (занимает 2–4 минуты с одной плановой
   перезагрузкой), после чего откроет рабочий стол.

### Переключение между Android и Windows (Dual-Boot)

- **Возврат в Android / Recovery**: зажмите Питание + Громкость Вниз до
  входа в fastboot, затем выполните:

  ```
  fastboot set_active a
  fastboot reboot          # загрузка в Android
  # или:
  fastboot reboot recovery # загрузка в OrangeFox Recovery
  ```

- **Запуск Windows**: в fastboot выполните
  `fastboot set_active b && fastboot reboot`.

---

## Важное уточнение от автора

Запускается только система и рабочий стол (вход на главный экран),
работает разгон процессора с ~0.3 МГц до базовой частоты, работает RPM.
Автоматизированной инструкции по полной проверке всего железа нет — автор
физически не успел её составить, поэтому просьба к тем, кто будет
повторять порт: проверяйте и дополняйте README сами, если что-то
заработало или, наоборот, сломалось не так, как здесь описано.

Порт основан на наработках по Redmi Note 12 4G от MakrSas
([MakrSas/topaz-woa](https://github.com/MakrSas/topaz-woa)). Дальнейшего
активного развития с текущей стороны не планируется — доделывать (тач,
кнопки, GPU, Wi-Fi/звук, OTG) предстоит сообществу, если найдётся
желающий.

---

## Благодарности и лицензия

- Базовая архитектура UEFI и драйверов платформы SM6225:
  [MakrSas/topaz-woa](https://github.com/MakrSas/topaz-woa) и
  [Project-Silicium/Mu-Silicium](https://github.com/project-topaz/Mu-Silicium).
- Адаптация под Redmi 15 4G (creek), карта памяти, драйверы CreekOtg и
  CreekTouch: allahhh228.
