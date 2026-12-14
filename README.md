## B Music

轻量音乐播放器

<a href="https://cubk1.github.io/b-music/ai-usage/">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="https://cubk1.github.io/b-music/ai-usage-dark.svg">
    <img alt="B Music 使用的 AI 模型和费用" src="https://cubk1.github.io/b-music/ai-usage-light.svg">
  </picture>
</a>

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
