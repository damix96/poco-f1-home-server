# Приложения и оболочка на POCO F1

Проверено 21 ноября 2026 года на установленном Mobian 13. В графической сессии пользователя mobian работают Phosh 0.46.0-3 (оболочка), Phoc 0.46.0-1 (композитор Wayland), phosh-osk-stub (управление экранной клавиатурой). Пакеты phosh-mobile-settings и phosh-plugins установлены. Инвентаризация выполнена по SSH без перезапуска графической сессии.

## Скриншот экрана по SSH

Агент снимает экран из PowerShell на ПК, из корня проекта. На F1 должен быть доступен SSH и запущен графический сеанс пользователя `mobian` (UID 1000). Через пользовательскую шину D-Bus агент вызывает встроенную службу снимков Phosh. Способ проверен в том числе на экране блокировки. Разблокировать телефон или устанавливать приложения для снимка не требуется.

```powershell
$phone = 'mobian@<PHONE_LAN_IP>'
$options = @(
    '-o', 'BatchMode=yes',
    '-o', 'ConnectTimeout=6',
    '-o', 'UserKnownHostsFile=~/.ssh/known_hosts',
    '-i', "$env:USERPROFILE/.ssh/poco-f1-mobian"
)
$name = "f1-screen-$(Get-Date -Format yyyyMMdd-HHmmss-fff).png"
$remote = "/tmp/$name"
$local = "firmware/$name"
$result = ssh @options $phone "DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus gdbus call --session --dest org.gnome.Shell.Screenshot --object-path /org/gnome/Shell/Screenshot --method org.gnome.Shell.Screenshot.Screenshot false false $remote"
if ($LASTEXITCODE -ne 0 -or $result -ne "(true, '$remote')") {
    throw "Phosh не подтвердил создание снимка: $result"
}
scp @options "${phone}:$remote" $local
if ($LASTEXITCODE -ne 0) { throw "Не удалось скачать $remote" }
Get-Item -LiteralPath $local
```

Первый аргумент `false` отключает курсор на снимке, второй отключает вспышку экрана. PNG в `firmware/` содержит кадр, который сформировала оболочка. При диагностике чёрного экрана этот кадр можно сопоставить с тем, что в тот же момент видно на физическом дисплее. 

## Приложения в меню

GIO в окружении работающего Phosh вернул 28 записей приложений, у которых should_show() истинно. Это список доступных ярлыков. На экране часть может находиться в избранном или скрываться переключателем адаптивных приложений. Названия ниже соответствуют локали сессии. В системном каталоге 78 файлов .desktop: туда входят также скрытые обработчики и страницы настроек. 

| Назначение | Ярлыки |
|---|---|
| Связь | Calls, Chats, Contacts, Geary |
| Интернет и карты | Firefox ESR Web Browser, Web, Maps, Weather |
| Фото, звук и документы | Camera, Image Viewer, Lollypop, Sound Recorder, Papers |
| Файлы и текст | Portfolio, Text Editor, Vim |
| Личные дела | Calculator, Calendar, Clocks, Endeavour |
| Система | Advanced Network Configuration, Console, Mobile Settings, Powersupply, Settings, Software, Usage, phone Tour |

В избранном стоят Calls, Chats, Web и Contacts. В режиме «только адаптивные» Phosh 0.46 проверяет X-Purism-FormFactor со значением Mobile;, X-KDE-FormFactor со значением handset; и пользовательский список force-adaptive. На этом телефоне Calendar, Endeavour и Firefox ESR включены в список принудительно. В режиме без поиска Phosh выделяет избранное отдельно от общего списка. Наличие Camera или Calls в меню подтверждает установленное приложение; работу модема и камеры проверяют отдельно.

## Установка приложений

**Из Debian.** Software — графический магазин. Через APT доступны пакеты для архитектуры arm64. Например, в репозитории, настроенном на F1, найден gnome-authenticator версии 4.6.2-6. Перед установкой можно проверить имя и версию через apt-cache policy; штатная установка — sudo apt install gnome-authenticator. Ярлык появится, если пакет предоставляет видимую запись .desktop.

**Из Flatpak.** На F1 уже стоят Flatpak 1.16.1 и плагин Flatpak для Software. У пользователя и системы список удалённых репозиториев пуст. Для самостоятельного подключения Flathub и выбора сборки aarch64:

~~~sh
flatpak remote-add --user --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
flatpak remote-ls --user --arch=aarch64 --app flathub
~~~

Далее применяется flatpak install --user flathub с выбранным ID, а для удаления — flatpak uninstall --user с тем же ID. Flatpak может отдельно скачать крупный runtime. В рамках исследования Flathub не подключался. [Документация Flatpak](https://docs.flatpak.org/en/latest/using-flatpak.html)

## Свой ярлык или приложение

**Ярлык Home Assistant.** Подготовлен файл local-homeassistant.desktop. Он открывает http://127.0.0.1:8123/ на самом F1 через /usr/bin/gio open. В этой сессии браузер по умолчанию — Firefox ESR. Файл прошёл desktop-file-validate на телефоне. Чтобы ярлык появился в меню одного пользователя, его помещают в ~/.local/share/applications/. Чтобы убрать — удаляют только эту копию. Сервер HA от этого не меняется. В текущую сетку ярлык не добавлялся.

**Нативное приложение.** На F1 проверены Python 3 с PyGObject, GTK 4.18 и libadwaita 1.7. Подходящий стек — Python + GTK 4 + libadwaita, либо C/Rust с теми же библиотеками. Начальная структура: Adw.Application с уникальным application_id, Adw.ApplicationWindow, адаптивная компоновка и .desktop с таким же ID в имени файла. Для нескольких панелей подходит Adw.NavigationSplitView, которая сворачивается на узком экране. В Exec ярлыка указывается установленный исполняемый файл. Строка X-Purism-FormFactor=Mobile; позволяет пройти фильтр Phosh после проверки в портретном режиме и с экранной клавиатурой. Для установки на один F1 достаточно пользовательского запускаемого файла и ярлыка; для распространения — пакет .deb или манифест Flatpak с доступным ARM64 runtime. Приложение видит собственные каталоги данных; доступ к аппаратуре и песочнице зависит от способа установки. [Разработка приложения GNOME](https://developer.gnome.org/documentation/tutorials/beginners.html) · [Сборка первого Flatpak](https://docs.flatpak.org/en/latest/first-build.html)

## Уведомления, плитки и изменение шторки

| Задача | Реализация |
|---|---|
| Показать событие, например «резервная копия готова» | Приложение отправляет Gio.Notification через Gio.Application.send_notification. Оболочка показывает уведомление согласно настройкам пользователя. Для действия по нажатию регистрируется действие приложения. |
| Включить уже поставленную плитку | В Mobile Settings открыть раздел верхней панели и блок Quick Settings. Настройка пользователя перечисляет дополнительные плитки и их порядок. |
| Сделать собственную постоянную кнопку | Модуль быстрого действия Phosh с виджетом PhoshQuickSetting. По нажатию выполняется действие; состояние и подпись обновляются, когда меняется состояние службы. |
| Изменить геометрию шторки или встроенный элемент | Патч исходников Phosh, сборка и тест отдельной графической сессии. Для изменения сетки меню или шторки достаточно работать с Phosh; Phoc отвечает за композицию окон и вывод. |

**Уведомления.** Запрос GetServerInformation в пользовательской D-Bus-сессии телефона вернул Phosh Notify Daemon 0.46.0, версия протокола 1.2. Для устойчивой привязки уведомлений к приложению нужны согласованные application ID и desktop ID; для активации приложения по уведомлению после выхода — D-Bus activation. Служба в Docker работает вне пользовательской графической сессии. Для локальных событий HA удобно отдельное пользовательское приложение, принимающее разрешённые события и показывающее уведомления. [Руководство GNOME по уведомлениям](https://developer.gnome.org/documentation/tutorials/notifications.html)

**Быстрые настройки.** Встроены, в частности, элементы Wi-Fi, Bluetooth, фонарика и поворота. Из дополнительных на F1 физически установлены Caffeine, Dark Mode / Color Scheme, Mobile Data, Night Light, Pomodoro, Scaling, Wi-Fi Hotspot и демонстрационная Simple Custom Quick Setting. Список sm.puri.phosh.plugins quick-settings сейчас пуст, поэтому дополнительные модули не выбраны. Список lock-screen управляется отдельно. Phosh следит за изменением quick-settings в GSettings, так что при выборе готовой плитки переустановка системы не нужна. Прямое присваивание ключу заменяет весь список; при автоматизации следует сохранить прежний порядок.

**Собственная плитка.** В скачанном дереве версии 0.46.0 есть законченный пример plugins/simple-custom-quick-setting/. Он содержит класс виджета, UI-шаблон GTK, GResource, регистрацию GIOModule и meson.build. Рабочая последовательность:

1. Взять пример под новым ID и именем модуля. Плитки этой версии оболочки используют GTK 3; отдельное мобильное приложение может использовать GTK 4.
2. В обработчике clicked подключить нужное действие. Для плитки «Свет» команды HA отправлять асинхронно, состояние получать от HA. Сетевой запрос в главном потоке задержит отрисовку всей оболочки. Токен хранить в пользовательском хранилище секретов.
3. Зарегистрировать класс через g_io_extension_point_implement с PHOSH_PLUGIN_EXTENSION_POINT_QUICK_SETTING_WIDGET. Собрать .so и описание .plugin с Types=quick-setting; и корректным путём Plugin. Для заголовков и pkg-config в Debian предусмотрен phosh-dev.
4. Пакет устанавливает файлы рядом со штатными плагинами в /usr/lib/aarch64-linux-gnu/phosh/plugins/ и обновляет кэш GIO-модулей штатным способом пакета. Сначала проверить в тестовой сессии, затем выбрать новый ID в Mobile Settings. В Phosh 0.46 каталог поиска quick settings задан при сборке. Демонстрационная плитка меняет собственную иконку и подпись; привязки к произвольной shell-команде в этом примере нет.

## Когда нужен патч самой оболочки

Для точной сборки Debian важны исходный пакет phosh той же версии и Debian-патчи к нему. apt source phosh=0.46.0-3 и apt build-dep phosh требуют настроенных источников deb-src; если текущий репозиторий уже перешёл на более свежую ревизию, искать исходный пакет нужной ревизии в Debian Snapshot. В проекте сохранён архив upstream 0.46.0, SHA-256 2a58cdece2fa3737d551dd976a450505f97de2371e6c2ab17be1c9bc7481d09c. [Проект Phosh](https://gitlab.gnome.org/World/Phosh/phosh) · [Версии Debian](https://snapshot.debian.org/package/phosh/)

В дереве исходников src/ui/settings.ui описывает компоновку шторки; src/quick-settings.c и src/ui/quick-settings.ui — встроенные и внешние плитки; src/app-grid.c — фильтрацию ярлыков. README.md и HACKING.md описывают среду разработки. Upstream использует meson setup _build, затем meson compile -C _build. Есть тестовый инструмент tools/custom-quick-settings-standalone.c. Для проверки оболочки предусмотрен запуск из дерева через _build/run с отдельным Phoc. Для постоянной поставки патча собрать версионированный Debian-пакет, сохранить штатную версию для отката и проверить новую графическую сессию при доступном SSH. В рамках исследования собственный плагин и патч оболочки на телефон не устанавливались.
