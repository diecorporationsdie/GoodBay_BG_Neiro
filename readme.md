# GooBayBG

Отделяет главный объект от фона (flood fill от краёв → компоненты связности → оценка контраста границы + близость к центру).

## Сборка

```cmd
cd /d C:\Users\Home\Desktop\GooBayBG
cl /O2 /std:c11 /MT /nologo /Iinclude /Fe:build\seg.exe main.c process.c batch.c bg.c cc.c sobel.c image.c stb_impl.c onnx_seg.c /link user32.lib
```

`-static` обязателен. `-Iinclude` нужен для `onnxruntime_c_api.h`.
`onnxruntime.dll` **не линкуется** — грузится в рантайме через `LoadLibrary`.

## ONNX / U²-Net

`seg.exe` пытается загрузить `build\models\u2netp.onnx` при старте.
Если DLL или модель не найдены — переключается на fallback (`channel_alpha`).

Раскладка для ONNX-режима:

```
build\
  seg.exe
  onnxruntime.dll           ← из onnxruntime-win-x64-1.17.3.zip
  models\
    u2netp.onnx             ← 4.7 МБ, быстрая
```

Замена на полную модель (лучше качество, медленнее) — просто
переименовать `u2net.onnx` → `u2netp.onnx` (имя файла в коде одно).
Или поправить путь в `process.c` в `init_onnx_once`.

## Структура

```
GooBayBG\
  main.c
  stb_image.h
  stb_image_write.h
  build\
    seg.exe
    input\     ← сюда кладёшь картинки (создать вручную)
    output\    ← сюда пишутся PNG с прозрачным фоном (создаётся само)
```

`input` и `output` ищутся **рядом с `seg.exe`**, то есть внутри `build\`.

Поддерживаемые входные форматы: `.png .jpg .jpeg .bmp .tga .gif .hdr .psd .pnm`.
`webp` и `heic` не поддерживаются.

## Режимы запуска

### Ярлык / двойной клик (нет аргументов)

Если в `build\models\` больше одной `.onnx` модели — появится меню выбора
модели (ПКМ-меню у курсора). Если одна — берётся автоматически.
Если моделей нет — fallback на `channel_alpha`.

```
build\seg.exe
```

### Одиночный файл

```cmd
build\seg.exe <in> <out.png> [tol] [--model NAME]
```

- `<in>` — картинка (jpg/png/bmp/...)
- `<out.png>` — куда писать
- `[tol]` — для fallback-режима (по умолчанию 40)
- `[--model NAME]` — имя модели без `.onnx` (например `u2net`, `u2netp`,
  `isnet-general-use`) или полный путь до `.onnx`

Примеры:

```cmd
build\seg.exe photo.jpg result.png
build\seg.exe photo.jpg result.png --model u2net
build\seg.exe photo.jpg result.png 40 --model C:\models\custom.onnx
```

### Пакетный режим с явной моделью

```cmd
build\seg.exe --model u2net
```

Берёт все файлы из `build\input\`, пишет в `build\output\`, меню не показывает.

## Модели

`build\models\` — папка с `.onnx`. Имена, которые распознаются в auto-detect
(по приоритету):

| Файл | Приоритет | Размер | Скорость |
|---|---|---|---|
| `u2net.onnx` | 1 | 176 МБ | ~300 мс/фото |
| `isnet-general-use.onnx` | 2 | 176 МБ | ~300 мс/фото |
| `u2netp.onnx` | 3 | 4.7 МБ | ~50 мс/фото |

Если в папке несколько моделей — при двойном клике покажется меню.
Чтобы переключиться между `u2net` и `u2netp`, **не переименовывай** один
в другой, а положи оба:

```
build\models\
  u2net.onnx        ← полная
  u2netp.onnx       ← быстрая
```

Тогда меню покажет оба варианта.

## Что видно в выводе

```
[run]  <...>\input\test.jpg (1920x1080) tol=40 bg=(255,255,255)
       kept c3, bg=87.4%, comps=5 -> <...>\output\test.png
```

- `bg=` — медиана цвета фона по периметру.
- `bg=%` — доля пикселей, признанных фоном.
- `comps=` — сколько компонент связности найдено.
- `kept cN` — какая компонента оставлена как главный объект.

## Частые проблемы

| Симптом | Что делать |
|---|---|
| `libwinpthread-1.dll not found` | собрал без `-static`. Пересобери с `-static`. |
| `load failed` / `[skip]` | файл в неподдерживаемом формате (webp/heic) или битый |
| `no input folder or empty` | нет папки `input` рядом с `seg.exe` (в `build\`) или она пустая |
| объект исчез целиком | слишком большой `tol` — уменьши (30 → 20 → 10) |
| фон остался вокруг объекта | слишком маленький `tol` — увеличь (60 → 80 → 100) |
| `stb_image.h: No such file` | хедеры не рядом с `main.c` или назвались `stb_image.h.txt` |