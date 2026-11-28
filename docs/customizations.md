# Все доработки и отличия от стандартной Mobian 13 на POCO F1

Единый реестр всех изменений поверх стоковой **Mobian 13 (Debian Trixie, ядро `6.18-sdm845 #6.18.60-1`, `aarch64`)** на **POCO F1 (`xiaomi,beryllium`)**: от загрузочного образа `boot` и внедеревных модулей ядра до системных сервисов, питания, сети, камер, голоса, Home Assistant и Telegram-бота.

> [!IMPORTANT]
> **Базовые реквизиты и доступ:**
> - **Wi-Fi:** `<PHONE_LAN_IP>` (пользователь `mobian`, SSH-ключ `~/.ssh/poco-f1-mobian`)
> - **Резервный USB-канал (RNDIS):** `10.66.0.1` (работает в Windows нативно даже при отвале Wi-Fi)
> - **Часовой пояс:** `<ваш часовой пояс>` (`+05:00`, синхронизирован с Home Assistant)
> - **Активный образ `boot`:** [`firmware/s5k3t1-front-camera/poco-boot-tianma-ft8719-smbx-cam-front-labfix2.img`](../kernel-dts/) (`47 652 864` байт, `SHA-256: 89a7e0a76b1759e9c82bd756dc8ca0701f6fa8f75c2238d0609abbd3abefd3b2`)

---

## 1. Загрузочный образ `boot` и Device Tree (DTB)

На POCO F1 раздел `boot` хранит ядро `Image.gz` с приклеенным DTB и initramfs. Поверх стокового `boot` Mobian 13 (`6.18.60-1`) накоплено **4 последовательных патча DTB** (все собраны в финальном `patched-frontcam-labfix2.dts`):

| # | Доработка в DTB | Причина / ошибка в стоке | Что изменено |
|---|---|---|---|
| 1 | **Гибридный профиль дисплея Tianma + сенсор FocalTech FT8719** | На телефоне установлен заменённый экран: стоковый образ `tianma` давал мёртвый тач, а `ebbg` давал шторм самонажатий (до 1114 ложных контактов за 5 мин на `6.12.90-1`, 76 за 5 мин на `6.18.60-1`). Подробно: [touchscreen.md](touchscreen.md) | Профиль панели `panel_novatek_nt36672a` (Tianma) + узел сенсора для внедеревного драйвера `xiaomi_ft8719` |
| 2 | **Зарядка `qcom_smbx` (`pmi8998-charger`)** | В стоке нет программного ограничения заряда (`charge_behaviour`), батарея на постоянном питании деградирует | Поддержка регулятора зарядки в паре с внедеревным модулем `qcom_smbx.ko` ([`firmware/qcom-smbx-charge-limit/`](../modules/qcom-smbx-charge-limit/)) |
| 3 | **Обе камеры: задняя IMX363 + автофокус BU64748 и фронтальная S5K3T1** | В стоковом DTB: 1) опечатка I²C-адреса автофокуса `bu64748` (`0x0c` вместо `0x76` → VCM не отвечал); 2) фронтальная камера 20 МП Samsung S5K3T1 вообще не описана | Исправлен адрес `bu64748` (`0x0c` → `0x76`); добавлен узел `s5k3t1@2d` на `cci/i2c-bus@0` (`csiphy2`, `MCLK2`, reset `tlmm 104`, `reg_cam2_avdd` / `reg_cam2_dvdd`) |
| 4 | **Фикс шторма прерываний `lab-over-current` (`labfix2`)** | После гашения экрана (`bl_power=4`) регулятор подсветки `lab` генерировал **11 819 IRQ/с** (`irq/125-lab-over-current`, `34.8% CPU` + `13 124/с IPI1`), не давая `cpu0` засыпать и нагревая телефон до `52–55 °C` (`~1.2–1.5 Вт`, `-1%` каждые 5 мин). Первая попытка (`labfix`, смена триггера `0x08` → `0x04`) не помогла — шторм возвращался при выключении экрана | В узле `lab` удалено ложное прерывание `ocp` и флаг `regulator-over-current-protection`. Защита от короткого замыкания **`sc-err` сохранена** |

> [!CAUTION]
> **Грабли при прошивке `boot` из Linux:** буква UFS-диска меняется между загрузками (`/dev/sde45` ↔ `/dev/sdf45`). **Никогда** не писать в жёстко заданный `/dev/sde45` — всегда резолвить `PART=$(readlink -f /dev/disk/by-partlabel/boot)` и проверять `case "$PART" in /dev/sd?45)`, после `dd` сверять SHA-256 чтения назад. Старые рабочие образы в `firmware/` не удалять.

---

## 2. Внедеревные модули ядра (Out-of-Tree)

| Модуль | Расположение | Назначение и причина |
|---|---|---|
| `xiaomi_ft8719.ko` | [`firmware/xiaomi-ft8719/`](../modules/xiaomi-ft8719/) | Драйвер тачскрина FocalTech FT8719 без ложных срабатываний на заменённом экране |
| `qcom_smbx.ko` | `/lib/modules/6.18-sdm845/updates/qcom_smbx.ko` ([`firmware/qcom-smbx-charge-limit/`](../modules/qcom-smbx-charge-limit/)) | Управление `charge_behaviour` (`auto` / `inhibit-charge`) контроллера PMI8998. **Нельзя делать `rmmod qcom_smbx`** (краш/потеря управления питанием) |
| `s5k3t1.ko.xz` | `/lib/modules/6.18-sdm845/...` ([`firmware/s5k3t1-front-camera/`](../modules/s5k3t1/)) | Драйвер фронтальной камеры Samsung S5K3T1 (20 МП, chip ID `0x3141`, I²C `0x2d`), отсутствующий в mainline `6.18` |

> [!WARNING]
> При обновлении версии ядра `6.18-sdm845` (через `apt upgrade`) внедеревные модули (`xiaomi_ft8719`, `qcom_smbx`, `s5k3t1`) и патченный `boot` (DTB) потребуют пересборки/повторной прошивки.

---

## 3. Энергопотребление, перегрев и отключение лишнего

### Найденные причины жора батареи и нагрева
1. **`irq/125-lab-over-current` (11 819 IRQ/с, 34.8% CPU)** — см. `labfix2` в разделе 1.
2. **Спам ядра `fastrpc` (`-22` ~30 раз/с, ~150% CPU)** — сломанные запросы к DSP через `fastrpc` забивали ядро и `journald`.
   - **Фикс:** `/etc/modprobe.d/blacklist-fastrpc.conf` (`blacklist fastrpc` + `install fastrpc /bin/true`).
3. **Бесконечный краш-цикл сенсорного DSP `slpi` (`5c00000.remoteproc`) каждые 40 секунд** — `USER-PD DOG detects stalled initialization` с постоянными дампами и перезагрузками DSP.
   - **Фикс:** остановка `slpi` (`echo stop > /sys/class/remoteproc/remoteproc3/state`) закреплена в `/etc/systemd/system/poco-power-tune.service`. Сенсоры ориентации стационарному серверу не нужны; `adsp` (звук), `mpss` (Wi-Fi/BT) и `cdsp` не тронуты.
4. **Цикл перезапуска + 28% CPU в тишине у `poco-voice`** — см. раздел 6.
5. **Сотовые демоны без SIM-карты** — отключены `ModemManager.service` и `q6voiced.service`. Bluetooth оставлен включённым (нужен Home Assistant для BLE-техники: стиральная/сушильная машины, холодильник, кондиционер).
6. **Тюнинг ядра** — `/etc/systemd/system/poco-power-tune.service`:
   - CPU governor `schedutil` на всех ядрах;
   - `vm.dirty_writeback_centisecs=1500`, `vm.laptop_mode=5` (меньше пробуждений UFS);
   - остановка `slpi`;
   - `iw dev wlan0 set power_save off` (см. грабли Wi-Fi в разделе 4).

### Лимит зарядки (защита батареи 30%–80%)
- **Конфиг:** `/etc/poco-charge-limit.conf` (`CHARGE_MIN=30`, `CHARGE_MAX=80`, редактируется без `sudo`).
- **Скрипт и таймер:** `/usr/local/bin/poco-charge-limit.sh`, `poco-charge-limit.service`, `poco-charge-limit.timer` (каждые 2 минуты переключает `/sys/class/power_supply/pmi8998-charger/charge_behaviour` между `auto` и `inhibit-charge`).

### Тумблер графического интерфейса (`greetd` / Phrog / Phoc)
- Замер показал, что при погашенном экране `phrog` потребляет всего **0.5–0.8% CPU**, поэтому графический ключ оставлен включённым по умолчанию.
- Для ручного или голосового/Telegram переключения в headless-режим установлен `/usr/local/bin/poco-gui on|off|status` (исходник: [`poco-assist/poco-gui.sh`](../power/poco-gui)) и правило `/etc/sudoers.d/poco-gui` (NOPASSWD на `enable/disable greetd.service`). Задокументировано в [`poco-assist/AGENTS.md`](https://github.com/damix96/poco-assist).

### Итог оптимизации питания (погашенный экран, все сервисы активны)
- `lab-over-current` IRQ: `11 819 / с` → **`0.0 / с`**
- Суммарные прерывания (IRQ + IPI): `~25 500 / с` → **`~1 100–1 500 / с`** (×20 снижение)
- `poco-voice` в тишине: `28.0% CPU` → **`< 0.5% CPU`**
- Сон ядер (`cpu-sleep`): `cpu0: 0%` → **`78–86%`**, `cpu4: 99.0–99.3%`
- Температура CPU в покое: `50–55 °C` → **`39–45 °C`**

---

## 4. Сеть, Wi-Fi и резервный USB-доступ (RNDIS)

### Авто-восстановление Wi-Fi (`poco-wifi-watchdog`)
- **Причина / ошибка:** на mainline SDM845 чип `ath10k_snoc` периодически не поднимается после перезагрузки (интерфейс `wlan0` вообще не появляется в NetworkManager), а включение `iw dev wlan0 set power_save on` дополнительно дестабилизировало связь.
- **Решение:**
  - `power_save` принудительно выставляется в **`off`**.
  - Установлен `/usr/local/bin/poco-wifi-watchdog` (исходник: [`poco-assist/poco-wifi-watchdog.sh`](../networking/wifi-watchdog/poco-wifi-watchdog.sh)) + `poco-wifi-watchdog.service` + `poco-wifi-watchdog.timer` (запуск каждые **2 минуты**).
  - Лестница восстановления при отсутствии пинга до роутера `<ROUTER_GW_IP>`:
    1. Сбой #1 (2 мин): `nmcli radio wifi on` + `nmcli device connect wlan0`
    2. Сбой #2 (4 мин): `systemctl restart NetworkManager`
    3. Сбой #3 (6 мин): перезагрузка модуля ядра `modprobe -r ath10k_snoc && modprobe ath10k_snoc` + `NetworkManager`
    4. Сбой #4 (8 мин): контролируемый `systemctl reboot` (с защитой от цикла перезагрузок `/var/lib/poco-wifi-watchdog-last-reboot` — не чаще 1 раза в 30 минут).

### USB-сеть Windows (`CDC ECM` → `RNDIS` с Microsoft OS-дескрипторами)
- **Причина / ошибка:** стоковый `/usr/sbin/mobile-usb-gadget` создавал интерфейс `ecm.usb0` (`CDC ECM`, `PID 0x0104`), для которого в Windows 10/11 нет штатного драйвера (устройство висело с ошибкой). Простой перевод на `ncm.usb0` (`PID 0x0105`) без Microsoft OS-дескрипторов Windows тоже не подхватывал автоматически.
- **Решение:** `/usr/sbin/mobile-usb-gadget` (бэкап: `/usr/sbin/mobile-usb-gadget.bak`) переведён на **`rndis.usb0`** (`usb_f_rndis`, `PID 0x0106`, `bDeviceClass=0xEF/0x02/0x01`, `os_desc`: `MSFT100`, `compatible_id=RNDIS`, `sub_compatible_id=5162001`, `MaxPower=500mA`).
- **Результат:** Windows 11 автоматически (без прав администратора и установки драйверов) поднимает `Remote NDIS Compatible Device` (`10.66.0.x`), и **`ssh mobian@10.66.0.1`** работает напрямую по кабелю.

---

## 5. Камеры (задняя 12 МП IMX363 + фронтальная 20 МП S5K3T1)

- **Сервис инициализации:** `/etc/systemd/system/poco-camera-init.service` — настраивает медиа-конвейер `media-ctl` при загрузке.
- **Права без root:** `/etc/udev/rules.d/99-poco-camera.rules` — выдаёт группе `video` права `0660` на `/dev/dma_heap/*` (без этого `libcamera` падал от имени `mobian`).
- **CLI-утилита:** `/usr/local/bin/poco-photo [back|front|both]` (исходник: [`poco-assist/poco-photo.sh`](../camera/poco-photo.sh)) — снимает JPEG с задней (`3840×2400`) и/или фронтальной (`2560×1600`) камеры.

---

## 6. Голосовой ассистент `poco-assist` и `poco-voice`

Пользовательские сервисы (`~/.config/systemd/user/`):
- `poco-assist.service` — HTTPS API (`<PHONE_LAN_IP>:8140`), обёртка над `agy` CLI.
  - **Фикс headless-авторизации:** в `poco-assist.service` и `agent_jobs.py` добавлен `SSH_CONNECTION=127.0.0.1`, чтобы `agy` работал после перезагрузки без разблокировки экрана и keyring.
  - **`agent_jobs.py`:** убран жёсткий таймаут 300с, добавлен выбор модели `--model` (`neon`/`pro`, `fast`, `flash` и др.), `agent_jobs.py status [имя]`, передача заметок в `resume`, уведомление в Telegram при падении.
  - **Стриминг в Telegram:** живой статус инструментов в 1 строку + отдельный финальный ответ.
- `poco-voice.service` — постоянное прослушивание настраиваемой ключевой фразы (Vosk + Piper TTS + `f1_audio.py`).
  - **Фикс #1 (доступ к звуку до разблокировки):** раньше `greetd` захватывал `/dev/snd/*` по ACL, из-за чего `f1_audio.py` падал каждые 5 секунд в бесконечном цикле. Добавлен пользователь `mobian` в группу `audio` + `/etc/udev/rules.d/99-poco-audio.rules` (`SUBSYSTEM=="sound", GROUP="audio", MODE="0660"`).
  - **Фикс #2 (VAD-гейт в [`poco-assist/voice.py`](https://github.com/damix96/poco-assist)):** раньше `Listener.capture()` гнал каждый 30 мс кадр тишины прямо в Vosk (`28.0% CPU` 24/7). Добавлен гейт на базе `self.vad.is_speech(frame)` (360 мс `pre_roll` + 1.05 с `hangover`) и буфер `parec --latency-msec=180` — нагрузка в тишине упала до **`< 0.5% CPU`**.

---

## 7. Telegram-бот `poco-telegram`, Mini App и Cloudflare Tunnel

- **Сервисы:** `poco-telegram.service` (Bun, `127.0.0.1:8141`) и `poco-tunnel.service` (`cloudflared` → `https://<your-domain>/webapp`).
- **Репозиторий:** [`poco-telegram/`](https://github.com/damix96/poco-telegram) (`damix96/poco-telegram`).
- **Ключевые доработки:**
  - Домофон (`src/templates/intercom.ts`): двери **Главный вход** (`camera.intercom_main_entrance`) и **Со двора** (`camera.intercom_courtyard`), cold-retry снимков, защита от подмены устаревшим кэшем, дублирование звонков в ЛС, кнопка `🔓 Открыть звонящего` (`hikconnect.unlock_active`).
  - Мониторинг железа (`src/core/sysmon.ts`, локальный `GET http://127.0.0.1:8141/sysmon`, снаружи `403`, проактивные алерты по CPU/перегреву/диску) и трекер батареи (`src/core/battery.ts`, SQLite `state/battery.db`, 3-панельный график `scripts/render_battery_chart.py`, команда `/battery`).
  - Telegram Mini App (`/live`, `https://<your-domain>/webapp`): HMAC-SHA256 валидация `initData`, on-demand MJPEG `640×480 @ 15fps` с обеих камер F1 и обеих камер домофона; внешний `/mcp` закрыт `403`.

---

## 8. Home Assistant (Docker)

- **Контейнер:** `homeassistant` (конфиг `/srv/homeassistant/config`, см. [`homeassistant/compose.yaml`](../homeassistant/compose.yaml)), доступен локально на `127.0.0.1:8123`.
- **Кастомный патч `hikconnect`:** в `/srv/homeassistant/config/custom_components/hikconnect/__init__.py` (оригинал сохранён в `__init__.py.bak`) добавлен сервис `hikconnect.unlock_active` для открытия именно той двери домофона, с которой идёт звонок.
- **Интеграции и автоматизации:** Xiaomi Home (объединены устройства из разных регионов: Китай + Сингапур), BLE-устройства через `hci0`, встроенное автооткрытие домофона по helpers (`input_boolean.intercom_auto_open`, `timer.intercom_auto_open` и др.), нативный MCP-сервер для `poco-assist`.
