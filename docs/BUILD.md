# Сборка Fluxy для Windows x64

Для сборки используйте Windows x64, MSYS2 UCRT64 с MinGW-w64, Qt 6 (Core, Gui, Widgets, Network, SVG, Linguist и инструменты сборки), CMake, Ninja, Boost, Thrift с компилятором, CPR, curl, OpenSSL, YAML-CPP, LevelDB и Go 1.27.3. Команды ниже рассчитаны на PowerShell с инструментами UCRT64 в PATH.

## Клиент

```powershell
git clone --recurse-submodules https://github.com/SeepTM/Fluxy.git
Set-Location Fluxy
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_GO_PARTS=OFF -DSKIP_UPDATER=ON -DSKIP_LEVELDB=OFF -DMIGRATE_LMDB=OFF -DUSE_HOTKEYS=ON
cmake --build build --target nekobox --parallel 4
```

Команда компилирует `Fluxy.exe`. Имя цели сохранено для совместимости. При повторной сборке после смены версии очистите кэш CMake или передайте полный номер в кавычках, например `'-DNKR_DEFAULT_VERSION=5.11.28.21'`. Для локальной сборки из патча сначала выберите тег `v5.11.28.19` и примените патч из комплекта.

## Ядро

```powershell
$env:GOOS = 'windows'
$env:GOARCH = 'amd64'
$env:CGO_ENABLED = '0'
$tags = 'with_clash_api,with_gvisor,with_quic,with_wireguard,with_utls,with_dhcp,with_shadowtls,with_grpc,with_acme,with_awg,with_tailscale,with_naive,with_naive_outbound,with_purego'
Push-Location core/server
go build -trimpath -tags $tags -o ../../build/FluxyCore.exe .
Pop-Location
```

Замены модулей закреплены в [core/server/go.mod](../core/server/go.mod). Для запуска отдельно нужны DLL среды UCRT64, плагины Qt, ресурсы и переводы, Xray-core и libcronet.dll. Для режима приложений добавьте WinDivert.dll и WinDivert64.sys из подписанной сборки x64 WinDivert 2.2.2. Как образец структуры используйте чистую папку соответствующего выпуска Fluxy. Не копируйте рабочие настройки.

## Автообновление Windows

Для перехода с 5.11.28.19 в стандартном ZIP обновления 5.11.28.21 нужен файл `nekobox_core.exe`: это требование старого установщика. При первом запуске Fluxy переименует его в `FluxyCore.exe`. Отдельный архив `Fluxy-5.11.28.21-Portable-Windows-x64.zip` для ручной установки сразу содержит `FluxyCore.exe`.

```powershell
Push-Location core/fluxupdate
go test ./...
go build -trimpath -ldflags '-H=windowsgui -s -w' -o ../../build/FluxyUpdate.exe .
Pop-Location
```

Поместите `FluxyUpdate.exe` рядом с `Fluxy.exe`. Для стабильного выпуска `vX.Y.Z.N` прикрепите к GitHub Release архив `Fluxy-X.Y.Z.N-Windows-x64.zip` с одной корневой папкой `Fluxy/`. Установщик принимает только файлы дистрибутива из списка `allowed` в `core/fluxupdate/main_windows.go`. При добавлении зависимостей проверьте этот список. Клиент использует размер и поле `digest` из API GitHub Releases.

## Проверки

```powershell
$p = Start-Process .\build\Fluxy.exe -ArgumentList '--app-proxy-selftest' -PassThru -Wait
if ($p.ExitCode -ne 0) { throw 'Ошибка автономного теста' }
Get-Content .\build\AppProxySelfTest.json
```

Тест охватывает правила выбора, формирование запросов, контроль ответов SOCKS и раздельный учёт трафика. Он не загружает сетевой драйвер и не проверяет работоспособность конкретного сервера.

Для проверки интерфейса используйте [fluxy_checks.cpp](../design-preview/qa/fluxy_checks.cpp). Сгенерируйте заголовок через Qt UIC, скомпилируйте тест с Qt Widgets и запустите в среде с плагином offscreen.

```powershell
uic src/nekobox/ui/mainwindow.ui -o build/ui_mainwindow.h
$flags = (pkg-config --cflags --libs Qt6Widgets) -split ' ' | Where-Object { $_ }
g++ -std=c++20 -Idesign-preview/stubs -Ibuild -Isrc design-preview/qa/fluxy_checks.cpp -o build/fluxy-check.exe @flags
$env:QT_QPA_PLATFORM = 'offscreen'
.\build\fluxy-check.exe res/qss/Studio.qss
```

[Рисование маскотов](../src/nekobox/ui/FluxyArt.hpp) используется и в интерфейсе, и в [генераторе иконки](../design-preview/qa/fluxy_icon.cpp). Готовая иконка уже включена в исходники.
