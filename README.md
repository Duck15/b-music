## B Music

轻量音乐播放器

## 构建

```bash
pip install fonttools
```

### For VS2022

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cmake --build build --config MinSizeRel
```

### For VS2026

```bash
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release
cmake --build build --config MinSizeRel
```
