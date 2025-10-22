# DR0Trace — Hookless API Tracer (Windows)

Трассер без мутных хуков. DR0–DR3 + VEH, с fallback на page‑guard. Логи — JSONL (готово для SIEM), Parquet через конвертер. Работает с CET, не трогает код.

**Зачем**: смотреть вызовы API стабильно, не ломая стек и не зависая от версий.  
**Как**: HW breakpoints по адресам/экспортам, VEH ловит `EXCEPTION_SINGLE_STEP`/`GUARD_PAGE`, стеки `RtlCaptureStackBackTrace`. Логи пишет DLL в named pipe, CLI — в файл.

## Сборка
Windows 10/11 x64, VS 2022, CMake ≥ 3.20.
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --config RelWithDebInfo --parallel
```

## CLI
```
dr0trace-cli launch   [--export MOD!FUNC]... [--addr 0xADDR]... [--mode auto|hw|guard] [--stack N] [--quota N] [--out FILE] -- <target> [args...]
dr0trace-cli attach   --pid PID [--export ...] [--addr ...] [--mode ...] [--stack N] [--quota N] [--out FILE]
dr0trace-cli self-check
dr0trace-cli dump-schema
```

- `--mode auto` — пробуем HW, если занято — переключаемся на guard.
- До 4 HW‑адресов; остальные — guard.
- Квоты: `--quota` событий/сек на поток (лишнее — drop с метрикой).
- Вывод: JSONL по строке на событие: время (QPC), тип (`hw`/`guard`), адрес, модуль:смещение, TID, стек.

## Пример
```powershell
# Аудит Sleep
.uild\RelWithDebInfo\dr0trace-cli.exe launch --export kernel32!Sleep --out .\out\events.jsonl -- .uild\RelWithDebInfo	arget_app.exe
type .\out\events.jsonl | more
```

## Архитектура
DLL грузится в целевой процесс (LoadLibrary). Читает конфиг из `Local\DR0TRACE_CFG_<pid>`, ставит VEH и точки HW/guard. События уходят в pipe. CLI создаёт pipe, пишет JSONL, умеет attach/launch.

Схема:
```
[CLI] --pipe--> [DLL in target] --VEH--> events(JSONL) --> [CLI writer] --> file
                       |-- HW breakpoints (DR0..3)
                       |-- Page Guard fallback
                       |-- Quotas/Stacks
```

## Ограничения
- Только x64. CET совместим, так как код не патчим.
- Если дебаггер уже держит DR, уходим в `guard` (логируем причину).
- Parquet через `tools/convert_json_to_parquet.py` (pyarrow).

Лицензия: MIT.
