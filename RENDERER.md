# Renderer benchmark

Измерение PixiJS 8 WebGL на заранее подготовленных динамических snapshots. Физический решатель в измерение не входит.

Команда:

```powershell
npm run benchmark:renderer
```

Сцены: 600, 2500, 5000, 10000 и 50000 объектов. Считаются FPS, CPU frame time, median/P95, стоимость обновления transforms, JS heap и draw calls.

CPU frame time — время CPU на подготовку и отправку кадра, не GPU time. Если FPS близок к частоте монитора, результат ограничен vsync.

## Текущее измерение PixiJS

Прогон `benchmark-results/run-renderer-1798459605152` после удаления Canvas 2D.

| Объекты | FPS median | CPU frame median, мс | CPU frame P95, мс | Transform median, мс | Draw calls | VSync |
| ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 600 | 164.84 | 0.30 | 0.50 | 0.10 | 2 | да |
| 2500 | 164.80 | 0.60 | 0.90 | 0.30 | 2 | да |
| 5000 | 164.84 | 0.70 | 1.10 | 0.30 | 2 | да |
| 10000 | 164.84 | 1.00 | 1.30 | 0.60 | 2 | да |
| 50000 | 118.74 | 4.20 | 5.01 | 2.80 | 2 | да |

Условия этого прогона: viewport 1424×861, `devicePixelRatio=1`, измеренная частота кадров монитора ≈ 82.6 Гц. `performance.memory.usedJSHeapSize` во всех случаях вернул одно квантованное значение 10000000 байт.

## Историческое сравнение Canvas 2D и PixiJS

Прогон `benchmark-results/run-renderer-1798458604002` зафиксировал выбор PixiJS 8 WebGL. Canvas 2D после этого удалён из приложения.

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

Условия того прогона: viewport 1424×861, `devicePixelRatio=1`, измеренная частота кадров монитора ≈ 163.9 Гц. `performance.memory.usedJSHeapSize` во всех случаях вернул одно квантованное значение 10000000 байт.
