# Toto Tune 0.1 (primera versión)

## Compilar sin instalar nada (GitHub)
1. Crea un repositorio en github.com y sube TODO el contenido de esta carpeta (incluida `.github`).
2. Pestaña Actions > "Windows build" > espera a que termine.
3. Descarga `TotoTune-Windows`. Si falla, copia el error y envíalo en el chat.

## Compilar en tu PC
Instala Visual Studio 2022 (C++ para escritorio), CMake y Git. Luego:
    cmake -B build -A x64
    cmake --build build --config Release

## FL Studio
Copia `Toto Tune.vst3` a `C:\Program Files\Common Files\VST3`, y en FL: Options > Manage plugins > Find installed plugins.

## Estado
Probado: motor de audio (Tests/test.cpp). Sin probar: compilación JUCE, interfaz, FL Studio.
Incluye: TOTO AI local (palabras clave), 5 presets, IN/OUT, medidores, low latency, vistas de EQ, Delay y Reverb.
Pendiente: interfaz como la imagen, modo claro/oscuro, formante, EQ de varias bandas, arrastrar para reordenar.
Añadido: auto de carreras animado cuando no hay audio (sin compilar todavía).
