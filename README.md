# POCO F1 (`beryllium`) Home Server on Mobian 13

> **Modular hardware fixes, kernel modules, Device Tree patches, power optimizations, networking watchdogs, dual-camera setup, and Home Assistant config for turning a Xiaomi POCO F1 (Snapdragon 845) into a reliable 24/7 Linux home server.**

Полный, модульный набор исправлений поверх стоковой **Mobian 13 (Debian Trixie, `aarch64`, ядро `6.18-sdm845`)** для **Xiaomi POCO F1 (`xiaomi,beryllium`)**: от устранения перегрева и шторма прерываний `11 819 IRQ/с` до аппаратного лимита заряда батареи `30–80%`, обеих камер (`IMX363` + `S5K3T1`), самовосстанавливающегося Wi-Fi, нативного USB RNDIS в Windows и Home Assistant в Docker.

Любой разработчик может **собрать весь домашний сервер целиком** или **взять только нужный фикс** (cherry-pick) из таблицы ниже.

---

## Cherry-Pick Table / Выбор нужного модуля

| Проблема на стоковой Mobian 13 | Решение в репозитории | Папка |
|---|---|---|
| Перегрев `52–55 °C` и жор батареи при выключенном экране (`irq/125-lab-over-current` = **11 819 IRQ/с**) | Удаление ложного `ocp` IRQ из узла `lab` в DTB (защита КЗ `sc-err` сохранена) | [`kernel-dts/`](kernel-dts/) (`03-lab-ocp-irq-fix.patch`) |
| Спам `fastrpc` (`-22`), краш-цикл сенсорного DSP `slpi` каждые 40 с, CPU не спит | Блэклист `fastrpc`, остановка `slpi`, `schedutil`, `laptop_mode`, аудио-права + скрипт аудита | [`power/`](power/) |
| Нет аппаратного лимита заряда (батарея деградирует на 100% 24/7) | Патченный модуль `qcom_smbx` (`charge_behaviour`: `auto` / `inhibit-charge`) + таймер `30–80%` | [`modules/qcom-smbx-charge-limit/`](modules/qcom-smbx-charge-limit/) |
| Не работает автофокус задней камеры (`bu64748` на неверном адресе `0x0c`) | Патч DTB `0x0c` → `0x76` + сервис перепривязки `imx363` | [`kernel-dts/`](kernel-dts/) + [`camera/`](camera/) |
| Не работает фронтальная камера 20 МП (Samsung S5K3T1) | Внедеревный драйвер `s5k3t1.ko` + патч DTB + `poco-photo.sh` | [`modules/s5k3t1/`](modules/s5k3t1/) + [`kernel-dts/`](kernel-dts/) + [`camera/`](camera/) |
| Отвал Wi-Fi после ребута (`ath10k_snoc`) или зависание из-за `power_save` | Watchdog с автодетектом шлюза и 4-ступенчатым восстановлением (до ребута с rate-limit) | [`networking/wifi-watchdog/`](networking/wifi-watchdog/) |
| Windows 10/11 не видит USB-сеть (`CDC ECM`) при отвале Wi-Fi | Замена `mobile-usb-gadget` на `RNDIS` + Microsoft OS Descriptors → нативный `ssh mobian@10.66.0.1` | [`networking/usb-rndis-windows/`](networking/usb-rndis-windows/) |
| Самонажатия (ghost touches) на **заменённом** экране (опционально!) | Порт драйвера Xiaomi `xiaomi_ft8719` (`beryllium-2`) + гибридный DTB Tianma/FT8719 | [`modules/xiaomi-ft8719/`](modules/xiaomi-ft8719/) |
| Home Assistant в Docker + запрет автосна при погашенном экране | `compose.yaml` (ARM64 + BLE D-Bus) + `server-awake.sh` + инструкция по `hikconnect` | [`homeassistant/`](homeassistant/) |

---

## Итог оптимизаций (погашенный экран, все сервисы активны)

- `lab-over-current` IRQ: `11 819 / с` → **`0.0 / с`**
- Суммарные прерывания (IRQ + IPI): `~25 500 / с` → **`~1 100–1 500 / с`** (~20× снижение)
- Сон ядер (`cpu-sleep`): `cpu0: 0%` → **`78–86%`**, `cpu4: 99.0–99.3%`
- Температура CPU в покое: `50–55 °C` → **`39–45 °C`**
- Батарея держится в безопасном коридоре **`30%–80%`** без вздутия

---

## Полная дорожная карта сборки сервера

1. **Установка Mobian 13** — разблокировка загрузчика и прошивка базового образа `sdm845`: [`docs/install.md`](docs/install.md)
2. **Резервный USB-доступ (Windows RNDIS)** — настройте в первую очередь, чтобы всегда иметь доступ `ssh mobian@10.66.0.1`: [`networking/usb-rndis-windows/`](networking/usb-rndis-windows/)
3. **Самовосстанавливающийся Wi-Fi** — установите [`networking/wifi-watchdog/`](networking/wifi-watchdog/)
4. **Оптимизация питания и тепла** — установите [`power/`](power/) и проверьте через `power-audit.py`
5. **Сборка модулей ядра** — соберите [`modules/qcom-smbx-charge-limit/`](modules/qcom-smbx-charge-limit/) и (по желанию) [`modules/s5k3t1/`](modules/s5k3t1/)
6. **Патчинг DTB и сборка `boot.img`** — примените нужные патчи через [`kernel-dts/`](kernel-dts/) и прошейте через `flash-boot-safe.sh`
7. **Камеры и Home Assistant** — настройте [`camera/`](camera/) и [`homeassistant/`](homeassistant/)

---

## Связанные проекты экосистемы

- **[poco-assist](https://github.com/damix96/poco-assist)** — локальный голосовой и CLI/HTTP ассистент на POCO F1 (wake word + VAD + MCP + управление сервером)
- **[poco-telegram](https://github.com/damix96/poco-telegram)** — Telegram-бот, мониторинг железа/батареи, управление домофоном и Mini App с живым видео с камер F1

---

## Документация (`docs/`)

| Документ | О чём |
|---|---|
| [`docs/customizations.md`](docs/customizations.md) | Сводный реестр всех отличий от стоковой Mobian 13, причин и фиксов |
| [`docs/install.md`](docs/install.md) | Выбор ОС и чистая установка Mobian 13 на POCO F1 |
| [`docs/hardware.md`](docs/hardware.md) | Периферия, Bluetooth (`crnv21.bin`), зарядка, SLPI, камеры, исследования |
| [`docs/touchscreen.md`](docs/touchscreen.md) | Диагностика самонажатий на заменённых экранах |
| [`docs/reinstall.md`](docs/reinstall.md) | Повторная установка, проверка `last_kmsg` и откат |
| [`docs/services.md`](docs/services.md) | Серверные службы и Home Assistant Container |
| [`docs/smart-home.md`](docs/smart-home.md) | Протоколы умного дома (Zigbee, BLE, Matter) и Xiaomi Home из разных регионов |
| [`docs/phosh.md`](docs/phosh.md) | Оболочка Phosh, скриншоты по SSH, ярлыки и плагины |
| [`docs/assistant.md`](docs/assistant.md) | Концепция личного ассистента на домашнем сервере |

---

## License

- Scripts, documentation, systemd units, udev rules, and build tools: **MIT License** (see [`LICENSE`](LICENSE)).
- Out-of-tree Linux kernel modules in [`modules/`](modules/): **GPL-2.0** (matching Linux kernel / upstream driver licenses).
