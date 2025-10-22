# Release

- Versioning: SemVer.
- Tag `vX.Y.Z`, build with CMake Presets `RelWithDebInfo` on Windows (VS 2022).
- Artifacts: `dr0trace-cli.exe`, `dr0trace.dll`, `examples/target_app.exe`, `schema/event.schema.json`.
- Bundle: zip with `bin/`, `schema/`, `README.md`, `LICENSE`.

Build:
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --config RelWithDebInfo --parallel
```

Smoke:
```powershell
.uild\RelWithDebInfo\dr0trace-cli.exe self-check
.uild\RelWithDebInfo\dr0trace-cli.exe launch --export kernel32!Sleep -- .uild\RelWithDebInfo\target_app.exe
Get-Content .\out\events.jsonl -TotalCount 5
```
