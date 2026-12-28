# Renderer benchmark

Сравнение Canvas 2D и PixiJS 8 WebGL на заранее подготовленных динамических snapshots. Физический решатель в измерение не входит.

Команда:

```powershell
npm run benchmark:renderer
```

Сцены: 600, 2500, 5000, 10000 и 50000 объектов. Для каждого renderer считаются FPS, CPU frame time, median/P95, стоимость обновления transforms, JS heap и draw calls для WebGL.

CPU frame time — время CPU на подготовку и отправку кадра, не GPU time. Если FPS близок к частоте монитора, результат ограничен vsync.

Последний прогон: `benchmark-results/run-renderer-1798458604002`.

| Объекты | Renderer | FPS median | CPU frame median, мс | CPU frame P95, мс | Transform median, мс | Draw calls | VSync |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | --- |
| 600 | Canvas 2D | 76.35 | 1.75 | 2.30 | 0.00 | н/д | нет |
| 600 | PixiJS WebGL | 164.84 | 0.50 | 0.70 | 0.20 | 2 | да |
| 2500 | Canvas 2D | 18.47 | 5.30 | 7.30 | 0.20 | н/д | нет |
| 2500 | PixiJS WebGL | 164.93 | 0.80 | 1.15 | 0.40 | 2 | да |
| 5000 | Canvas 2D | 8.78 | 11.90 | 15.36 | 0.35 | н/д | нет |
| 5000 | PixiJS WebGL | 164.80 | 1.20 | 2.15 | 0.70 | 2 | да |
| 10000 | Canvas 2D | 4.82 | 26.70 | 33.85 | 0.70 | н/д | нет |
| 10000 | PixiJS WebGL | 164.88 | 1.40 | 2.11 | 0.80 | 2 | да |
| 50000 | Canvas 2D | 0.97 | 908.15 | 1308.32 | 3.50 | н/д | нет |
| 50000 | PixiJS WebGL | 134.95 | 4.10 | 6.10 | 2.80 | 2 | нет |

Условия прогона: viewport 1424×861, `devicePixelRatio=1`, измеренная частота кадров монитора ≈ 163.9 Гц. `performance.memory.usedJSHeapSize` во всех случаях вернул одно квантованное значение 10000000 байт, поэтому эта метрика не различает renderer.

Основной renderer: **PixiJS 8 WebGL**. Canvas 2D остаётся через `?renderer=canvas2d`.
