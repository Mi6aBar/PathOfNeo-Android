# Как изменить порт и собрать свой APK

## Что можно изменить

| Файл в `app/src/main/java/com/winlator/cmod/` | Назначение |
| --- | --- |
| [NeoHome.java](app/src/main/java/com/winlator/cmod/NeoHome.java) | Меню, выбор частоты, профили CPU, конфигурация Wine, DXVK и звука |
| [NeoControls.java](app/src/main/java/com/winlator/cmod/NeoControls.java) | Мультитач, раскладка кнопок, камера и пропуск роликов |
| [NeoBundle.java](app/src/main/java/com/winlator/cmod/NeoBundle.java) | Проверка встроенного архива и распаковка во временный каталог |
| [NeoEffects.java](app/src/main/java/com/winlator/cmod/NeoEffects.java) | Обратимое изменение частиц на известных версиях ресурсов |
| [XServerDisplayActivity.java](app/src/main/java/com/winlator/cmod/XServerDisplayActivity.java) | Игровая поверхность, запуск среды и подключение сенсорного слоя |

[Модуль синхронизации](timing/movies.cpp) написан на C++ для x86. Он разделяет частоту обслуживания видеоплеера и часы сценария. Широкоэкранный режим требует совместимого плагина в папке scripts. Экспериментальный код автоприцеливания в `aim/` отключён и в сборку не входит.

## Подготовка

Проверенная среда — Windows x64, JDK 21, Gradle 8.13, Android SDK Platform 35, Build Tools 36.0.0, Python 3.10+ и zstandard 0.26.0. Команды ниже выполняются в PowerShell. Заложите около 30 ГБ свободного места для архива, кэшей и промежуточных APK.

1. Установите SDK и JDK. В PATH нужны `java` и `keytool`. Укажите корневой каталог SDK в `ANDROID_HOME`.
2. Клонируйте репозиторий. Для повторения данного релиза используйте тег `v1.0.1`.
3. Подготовьте APK из релиза. Если он уже скачан, пропустите вызов download.py и подставьте его путь в restore.py.

```powershell
git clone --branch v1.0.1 https://github.com/Mi6aBar/PathOfNeo-Android.git
cd PathOfNeo-Android
$env:ANDROID_HOME = "$env:LOCALAPPDATA\Android\Sdk"
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install zstandard==0.26.0
.\.venv\Scripts\python.exe tools/download.py --out dist
.\.venv\Scripts\python.exe tools/restore.py dist/PathOfNeo-Release.apk
```

Скрипт сверяет APK с [SHA256SUMS.txt](SHA256SUMS.txt), извлекает ресурсы среды и модуль таймингов, восстанавливает кэш Zstandard и проверяет GameData.tar. Он не запускает Windows-программы. Запускайте его один раз в чистой рабочей копии. Для сборки только оболочки достаточно `--runtime-only`. В этом режиме сама игра в APK не попадёт.

## Собрать Debug

```powershell
.\gradlew.bat :app:assembleDebug
if ($LASTEXITCODE) { throw "Gradle failed" }
.\.venv\Scripts\python.exe tools/single_apk.py
```

Результат — `Android-port/PathOfNeo-Full.apk`. Он использует локальный отладочный сертификат и отдельный пакет `com.winlator.neo`. Меняйте исходники и повторяйте эти две команды. Для последующих итераций после распаковки игры достаточно ставить поверх своего Debug маленький `app/build/outputs/apk/debug/app-debug.apk`. При сборке на Linux используйте `./gradlew` и Python из своей виртуальной среды.

## Собрать Release со своей подписью

Храните свои ключи и пароли за пределами рабочей копии. Создайте хранилище через Android Studio или keytool. В приватный файл параметров в кодировке UTF-8 добавьте по одной строке `имя=значение` для полей `storeFile` (абсолютный путь с прямыми слешами), `keyAlias`, `storePassword` и `keyPassword`. Задайте переменные PowerShell `$keystore` и `$properties` как пути к хранилищу и этому файлу. Не добавляйте их в Git.

```powershell
.\gradlew.bat :app:assembleRelease
if ($LASTEXITCODE) { throw "Gradle failed" }
.\.venv\Scripts\python.exe tools/single_apk.py --release --keystore $keystore --signing-properties $properties
```

Итоговый файл — `Android-port/PathOfNeo-Release.apk`. В релизе включены R8, удаление неиспользуемых ресурсов и проверка подписи. Используйте свой Debug для установки рядом с опубликованной версией. Приложение с другим сертификатом не сможет обновить оригинальный релиз. Целевой API 28 выбран для работы Wine с исполняемыми файлами в каталоге приложения. Сборка предназначена для локальной установки.

## Дополнительные компоненты

* Чтобы изменить [timing/movies.cpp](timing/movies.cpp), установите Visual Studio 2022 Build Tools с инструментами C++ x86 и Windows SDK. Запустите `.\timing\build.cmd` до Gradle. Для другой установки Visual Studio поправьте путь к vcvars32.bat.
* Чтобы пересобрать DSOAL, используйте `cmake -S third_party/dsoal -B work/dsoal -G "Visual Studio 17 2022" -A Win32`, затем `cmake --build work/dsoal --config Release`. Скопируйте dsound.dll в `app/runtime/assets/neo-audio/`. Там же лежит 32-битная OpenAL Soft под именем dsoal-aldrv.dll.
* Восстановление из публичного APK использует готовые библиотеки и двоичные данные. При замене среды [tools/runtime.py](tools/runtime.py) принимает оригинальный APK Winlator Cmod 13.1.1 и сверяет его SHA-256. Сведения о компонентах приведены в [NOTICE.md](NOTICE.md).
* `tools/effects.py` создаёт таблицу параметров частиц из каталога с `common/Effects`. Используйте отдельную копию данных. При замене GameData.tar обновите GameData.sha256 и укажите новый путь `--cache`. Пакетировщик проверяет хеш распакованных данных перед подписью.
* Для замеров запустите игру и выполните `python tools/fps.py 30` с подключённым через ADB телефоном. Скрипт использует метки показа SurfaceFlinger. Имена поверхностей и доступность статистики зависят от прошивки.
* Для проверки установки без затрагивания основной игры есть вариант `:app:assemblePackCheck` и `tools/single_apk.py --check-build`. Он использует отдельный пакет `com.winlator.neo.packcheck`.

Пожалуйста, проверяйте изменения в игровом процессе, в меню и в сюжетных роликах. В pull request опишите модель устройства, параметры запуска и результаты. Не добавляйте к изменениям данные игры, приватные ключи или сохранения.
