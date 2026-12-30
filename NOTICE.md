# Происхождение компонентов

Это неофициальная адаптация для Android. Разработчики оригинальной игры и владельцы торговых марок не участвуют в сопровождении этого репозитория.

## Исходный код и зависимости

* [Winlator](https://github.com/brunodev85/winlator) и [Winlator Cmod](https://github.com/coffincolors/winlator/tree/49bfb90fce932107cf6a7c1af62f910e7a1a2bfd). Исходная база Android-приложения взята из Cmod, коммит 49bfb90. См. [лицензию MIT](LICENSE). Изменены экран запуска, управление, настройки окружения, установка данных, работа с видео и сборка.
* В среде использованы двоичные компоненты из [Winlator Cmod 13.1.1](https://github.com/coffincolors/winlator/releases/tag/cmod_v13.1). В их числе [Wine](https://www.winehq.org/), [Box64](https://github.com/ptitSeb/box64), [FEX](https://github.com/FEX-Emu/FEX), [DXVK](https://github.com/doitsujin/dxvk), [PulseAudio](https://www.freedesktop.org/wiki/Software/PulseAudio/), [Mesa](https://mesa3d.org/), [SDL](https://github.com/libsdl-org/SDL) и [OpenXR](https://github.com/KhronosGroup/OpenXR-SDK). Их исходники и лицензии сопровождаются соответствующими проектами. Ветка приложения использует готовые библиотеки ARM64.
* [MatrixSFDFrameRateFix](https://github.com/xSpipeR/MatrixSFDFrameRateFix) от SpipeR. В [timing/](timing/) находятся изменённые исходники плагина и [лицензия](timing/LICENSE.txt).
* [DSOAL](https://github.com/kcat/dsoal/tree/7ce0fbd4a2f40a8417af0a1e418b44e0c29c7bdf) и [fmt 11.2.0](https://github.com/fmtlib/fmt/tree/11.2.0). Локальные исходники и лицензии находятся в [third_party/dsoal](third_party/dsoal/).
* [OpenAL Soft 1.25.2](https://github.com/kcat/openal-soft/tree/1.25.2). Использована динамическая библиотека Win32. См. [лицензию OpenAL](licenses/OpenAL-LICENSE.txt) и [pffft](licenses/OpenAL-pffft-LICENSE.txt).
* [Matrix PON Framerate Fix](https://github.com/adc-ax/Matrix-PON-Framerate-Fix/tree/8c7a9dcce50cadbe1461f898f8e6e5404f1f4c4d) на основе [WidescreenFixesPack](https://github.com/ThirteenAG/WidescreenFixesPack) обеспечивает широкий экран и регулировку лимита FPS.
* [MidiSynth](app/libs/MidiSynth/LICENSE.txt) и зависимости в [app/build.gradle](app/build.gradle) сохраняют собственные лицензии.

## Данные PC-игры

Релиз поставляется со скомпилированной PC-игрой и ресурсами. Исходного кода оригинального игрового движка здесь нет. Лицензия на код Android-порта не передаёт прав на название, произведения, игровой контент и сторонние файлы.

Вместо требующего Windows-драйвера дискового загрузчика в комплекте используется предоставленный сторонний Matrix3.exe 1.0. Его происхождение независимо не подтверждено. Не запускайте его отдельно на компьютере, если не доверяете источнику. Указанные хеши идентифицируют конкретные файлы и не являются заключением об их безопасности.

| Файл | SHA-256 |
| --- | --- |
| Matrix3.exe | `b79e4f3b71512a6294f8b1b4f932b60158b10d9817054074c9976a5420b64664` |
| dinput8.dll | `a07f2b90b0ea9cffb568218e500ea3280b750c195e83d82a6bb7a252642708e3` |
| scripts/TheMatrixPathOfNeo.WidescreenFix.asi | `bbb7b0774f033f6e2b9c40d9afba0832ec4da09cec64b15ee76d62608f66c430` |

В [SHA256SUMS.txt](SHA256SUMS.txt) записаны хеши двух томов и извлечённого APK. Отпечаток SHA-256 публичного сертификата подписи версии 1.0.1 — `71e2b421153db5dcea4a4eee1ddb427b8a20307326c3e6b7c1a6a949a96d1f4e`.
