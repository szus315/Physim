import { existsSync, readFileSync, writeFileSync } from 'node:fs';
import path from 'node:path';

function sorted(values) {
  return [...values].sort((a, b) => a - b);
}

function median(values) {
  if (!values.length) return 0;
  const s = sorted(values);
  return s[Math.floor(s.length / 2)];
}

function percentile(values, p) {
  if (!values.length) return 0;
  const s = sorted(values);
  const index = Math.min(s.length - 1, Math.max(0, Math.round((s.length - 1) * p)));
  return s[index];
}

function spread(values) {
  if (!values.length) return { min: 0, max: 0, median: 0, p05: 0, p95: 0, stddev: 0 };
  const s = sorted(values);
  const mean = values.reduce((a, b) => a + b, 0) / values.length;
  const variance = values.reduce((acc, value) => acc + (value - mean) ** 2, 0) / Math.max(1, values.length - 1);
  return {
    min: s[0],
    max: s[s.length - 1],
    median: median(values),
    p05: percentile(values, 0.05),
    p95: percentile(values, 0.95),
    stddev: Math.sqrt(variance),
  };
}

function svgLineChart(title, series, xLabel, yLabel) {
  const width = 760;
  const height = 300;
  const pad = 46;
  const xs = series.flatMap((item) => item.points.map((p) => p.x));
  const ys = series.flatMap((item) => item.points.map((p) => p.y));
  if (xs.length === 0) {
    return `<section><h2>${title}</h2><p>Нет данных.</p></section>`;
  }
  const minX = Math.min(...xs, 0);
  const maxX = Math.max(...xs, 1);
  const minY = 0;
  const maxY = Math.max(...ys, 1) * 1.1;
  const xOf = (x) => pad + ((x - minX) / Math.max(1e-9, maxX - minX)) * (width - pad * 2);
  const yOf = (y) => height - pad - ((y - minY) / Math.max(1e-9, maxY - minY)) * (height - pad * 2);
  const colors = ['#6cb6ff', '#8dffb0', '#ffcc66', '#ff8d8d', '#d2a8ff', '#79d4c8', '#f0a0c8', '#c0d0ff'];
  const paths = series
    .map((item, index) => {
      const d = item.points
        .map((point, i) => `${i === 0 ? 'M' : 'L'} ${xOf(point.x).toFixed(1)} ${yOf(point.y).toFixed(1)}`)
        .join(' ');
      const dots = item.points
        .map((point) => `<circle cx="${xOf(point.x).toFixed(1)}" cy="${yOf(point.y).toFixed(1)}" r="2.5" fill="${colors[index % colors.length]}"/>`)
        .join('');
      return `<path d="${d}" fill="none" stroke="${colors[index % colors.length]}" stroke-width="2"/>${dots}`;
    })
    .join('');
  const legend = series
    .map((item, index) => `<span style="color:${colors[index % colors.length]}">${item.name}</span>`)
    .join(' · ');
  return `<section><h2>${title}</h2><p>${legend}</p><svg viewBox="0 0 ${width} ${height}" width="100%" height="300">
    <rect x="0" y="0" width="${width}" height="${height}" fill="#171c27"/>
    <text x="${pad}" y="18" fill="#9aa6bd" font-size="12">${yLabel}</text>
    <text x="${width - 180}" y="${height - 10}" fill="#9aa6bd" font-size="12">${xLabel}</text>
    ${paths}
  </svg></section>`;
}

function groupBy(items, keyFn) {
  const map = new Map();
  for (const item of items) {
    const key = keyFn(item);
    if (!map.has(key)) map.set(key, []);
    map.get(key).push(item);
  }
  return map;
}

function repeatStats(test) {
  const values = Array.isArray(test.repeatMeans) ? test.repeatMeans.map(Number) : [Number(test.meanStepMs || 0)];
  return spread(values);
}

function parseTimeline(runDir) {
  const file = path.join(runDir, 'timeline.csv');
  if (!existsSync(file)) return [];
  const lines = readFileSync(file, 'utf8').trim().split(/\r?\n/);
  const rows = [];
  for (let i = 1; i < lines.length; ++i) {
    const parts = lines[i].split(',');
    if (parts.length < 7) continue;
    rows.push({
      scenario: parts[0],
      bodies: Number(parts[1]),
      repeat: Number(parts[2]),
      step: Number(parts[3]),
      stepMs: Number(parts[4]),
      contacts: Number(parts[5]),
      awake: Number(parts[6]),
    });
  }
  return rows;
}

function ratioFromMedian(test) {
  const budgetMs = 1000 / Number(test.hz || 1);
  return test.meanStepMs > 0 ? budgetMs / test.meanStepMs : 0;
}

function timelineBlocks(timeline) {
  const blocks = [];
  let current = null;
  for (const row of timeline) {
    if (
      !current ||
      row.scenario !== current.scenario ||
      row.bodies !== current.bodies ||
      row.repeat !== current.repeat ||
      row.step < current.lastStep
    ) {
      current = { scenario: row.scenario, bodies: row.bodies, repeat: row.repeat, lastStep: row.step, rows: [] };
      blocks.push(current);
    }
    current.lastStep = row.step;
    current.rows.push(row);
  }
  return blocks;
}

function sleepBlockFor(blocks, test, used) {
  const index = blocks.findIndex(
    (block, i) => !used.has(i) && block.repeat === 0 && block.scenario === test.scenario && block.bodies === test.bodies,
  );
  if (index < 0) return [];
  used.add(index);
  return blocks[index].rows;
}

function awakeCost(samples) {
  const measured = samples.filter((row) => row.stepMs > 0);
  const active = measured.filter((row) => row.awake > 0).map((row) => row.stepMs);
  const asleep = measured.filter((row) => row.awake === 0).map((row) => row.stepMs);
  return {
    activeMean: active.length ? active.reduce((a, b) => a + b, 0) / active.length : null,
    asleepMean: asleep.length ? asleep.reduce((a, b) => a + b, 0) / asleep.length : null,
    activeSamples: active.length,
    asleepSamples: asleep.length,
  };
}

export function writeResearchReport(runDir) {
  const summary = JSON.parse(readFileSync(path.join(runDir, 'summary.json'), 'utf8'));
  const metadata = existsSync(path.join(runDir, 'metadata.json'))
    ? JSON.parse(readFileSync(path.join(runDir, 'metadata.json'), 'utf8'))
    : {};
  const tests = summary.tests || [];
  const threadTests = tests.filter((test) => test.group === 'threads' || (!test.group && ['dense-contacts', 'continuous-motion', 'scripted-drag'].includes(test.scenario) && test.hz === 320 && test.substeps === 4 && test.workerAuto === false));
  const freqTests = tests.filter((test) => test.group === 'frequency' || (!test.group && test.scenario === 'dense-contacts' && test.bodies === 600 && test.workerAuto !== false && [1, 2, 4, 8].includes(test.substeps)));
  const sleepTests = tests.filter((test) => test.group === 'sleeping' || (!test.group && ['stack-stability', 'dense-contacts'].includes(test.scenario) && test.hz === 320 && test.substeps === 4 && test.workerAuto !== false && [true, false].includes(test.sleeping)));
  const tunnelTests = tests.filter((test) => test.group === 'tunnel' || String(test.scenario).startsWith('tunnel-'));
  const timeline = parseTimeline(runDir);
  const blocks = timelineBlocks(timeline);
  const usedSleepBlocks = new Set();
  const sleepSamples = sleepTests.map((test) => sleepBlockFor(blocks, test, usedSleepBlocks));

  const bodySeries = [];
  for (const workers of [1, 8]) {
    for (const [scenario, items] of groupBy(
      threadTests.filter((test) => test.workers === workers),
      (test) => test.scenario,
    )) {
      bodySeries.push({
        name: `${scenario} / ${workers} thr`,
        points: items
          .slice()
          .sort((a, b) => a.bodies - b.bodies)
          .map((test) => ({ x: test.bodies, y: test.meanStepMs })),
      });
    }
  }

  const threadSeries = [];
  for (const [key, items] of groupBy(threadTests, (test) => `${test.scenario}/${test.bodies}`)) {
    threadSeries.push({
      name: key,
      points: items
        .slice()
        .sort((a, b) => a.workers - b.workers)
        .map((test) => ({ x: test.workers, y: test.stepsPerSec })),
    });
  }

  const efficiencyRows = [];
  const efficiencySeries = [];
  for (const [key, items] of groupBy(threadTests, (test) => `${test.scenario}|${test.bodies}`)) {
    const one = items.find((test) => test.workers === 1);
    if (!one) continue;
    const points = [];
    for (const test of items.slice().sort((a, b) => a.workers - b.workers)) {
      const speedup = one.meanStepMs > 0 ? one.meanStepMs / test.meanStepMs : 0;
      const stats = repeatStats(test);
      efficiencyRows.push({
        key,
        scenario: test.scenario,
        bodies: test.bodies,
        workers: test.workers,
        speedup,
        efficiency: speedup / test.workers,
        meanStepMs: test.meanStepMs,
        stddev: test.meanStepMsStddev,
        repeatMin: stats.min,
        repeatMax: stats.max,
        repeatMedian: stats.median,
        repeatP05: stats.p05,
        repeatP95: stats.p95,
        realtimeRatio: ratioFromMedian(test),
        correctnessPassed: test.correctnessPassed,
      });
      points.push({ x: test.workers, y: speedup / test.workers });
    }
    efficiencySeries.push({ name: key, points });
  }

  const optimalByCategory = [];
  for (const [scenario, items] of groupBy(threadTests, (test) => test.scenario)) {
    for (const [bodies, subset] of groupBy(items, (test) => String(test.bodies))) {
      const best = subset.slice().sort((a, b) => a.meanStepMs - b.meanStepMs)[0];
      const one = subset.find((test) => test.workers === 1);
      optimalByCategory.push({
        scenario,
        bodies: Number(bodies),
        workers: best.workers,
        meanStepMs: best.meanStepMs,
        speedupVs1: one && best.meanStepMs > 0 ? one.meanStepMs / best.meanStepMs : 1,
        realtimeRatio: ratioFromMedian(best),
      });
    }
  }

  const freqSeries = [];
  for (const substeps of [1, 2, 4, 8]) {
    freqSeries.push({
      name: `${substeps} substeps`,
      points: freqTests
        .filter((test) => test.substeps === substeps)
        .sort((a, b) => a.hz - b.hz)
        .map((test) => ({ x: test.hz, y: ratioFromMedian(test) })),
    });
  }

  const substepSeries = [];
  for (const hz of [60, 320, 1200, 6400]) {
    substepSeries.push({
      name: `${hz} Hz`,
      points: freqTests
        .filter((test) => Number(test.hz) === hz)
        .sort((a, b) => a.substeps - b.substeps)
        .map((test) => ({ x: test.substeps, y: test.meanStepMs })),
    });
  }

  const sleepSeries = [];
  sleepTests.forEach((test, index) => {
    sleepSeries.push({
      name: `${test.scenario} sleep=${test.sleeping}`,
      points: sleepSamples[index].map((row) => ({ x: row.step, y: row.awake })),
    });
  });

  const tunnelSeries = [];
  for (const [key, items] of groupBy(tunnelTests, (test) => `${test.scenario} ccd=${test.ccd}`)) {
    tunnelSeries.push({
      name: key,
      points: items
        .slice()
        .sort((a, b) => a.hz - b.hz)
        .map((test) => ({ x: test.hz, y: test.tunneled ? 1 : 0 })),
    });
  }

  const recommendations = [];
  for (const bodies of [600, 2500, 10000]) {
    const dense = threadTests.filter((test) => test.scenario === 'dense-contacts' && test.bodies === bodies);
    const motion = threadTests.filter((test) => test.scenario === 'continuous-motion' && test.bodies === bodies);
    const drag = threadTests.filter((test) => test.scenario === 'scripted-drag' && test.bodies === bodies);
    if (dense.length === 0) continue;
    const pick = (subset) => (subset.length ? subset.slice().sort((a, b) => a.meanStepMs - b.meanStepMs)[0] : null);
    const bestDense = pick(dense);
    const bestMotion = pick(motion);
    const bestDrag = pick(drag);
    const freqRealtime = freqTests
      .filter((test) => test.substeps === 4 && ratioFromMedian(test) >= 1)
      .sort((a, b) => b.hz - a.hz)[0];
    recommendations.push({
      size: bodies <= 600 ? 'small' : bodies <= 2500 ? 'medium' : 'large',
      bodies,
      denseWorkers: bestDense.workers,
      denseMeanStepMs: bestDense.meanStepMs,
      denseRealtimeRatioAt320: ratioFromMedian(bestDense),
      motionWorkers: bestMotion ? bestMotion.workers : 0,
      dragWorkers: bestDrag ? bestDrag.workers : 0,
      measuredMaxRealtimeHzAt4Substeps600Bodies: bodies === 600 && freqRealtime ? freqRealtime.hz : null,
    });
  }

  const html = `<!doctype html><html lang="ru"><head><meta charset="utf-8"><title>Physics research</title>
  <style>body{font-family:Segoe UI,sans-serif;background:#12151c;color:#e8edf7;padding:24px} table{border-collapse:collapse;width:100%;margin:12px 0}
  td,th{border:1px solid #2a3142;padding:6px 8px;text-align:right} th{background:#1b2230} .ok{color:#8dffb0} .bad{color:#ff8d8d}
  section{margin:28px 0} p.note{color:#9aa6bd;max-width:980px}</style></head><body>
  <h1>Исследование производительности Box2D backend</h1>
  <p>Каталог: ${runDir}</p>
  <p>CPU: ${metadata.cpuModel || 'n/a'}, логических процессоров: ${metadata.logicalProcessors || 'n/a'}, Box2D ${metadata.box2dVersion || '3.2.0'}</p>
  <p class="note">В таблицах используется медиана повторов. Самый быстрый запуск не выбирается как эталон. Ускорение считается относительно однопоточного режима той же сцены.</p>
  ${svgLineChart('Производительность в зависимости от количества тел', bodySeries, 'тела', 'median mean step ms')}
  ${svgLineChart('Пропускная способность в зависимости от потоков', threadSeries, 'workers', 'steps/s')}
  ${svgLineChart('Эффективность многопоточности', efficiencySeries, 'workers', 'speedup / workers')}
  <section><h2>Эффективность многопоточности</h2>
  <table><tr><th>Сцена</th><th>Workers</th><th>Median ms</th><th>Stddev</th><th>Min</th><th>Max</th><th>P05</th><th>P95</th><th>Speedup</th><th>Efficiency</th><th>Sim/real</th></tr>
  ${efficiencyRows
    .map(
      (row) =>
        `<tr><td>${row.key}</td><td>${row.workers}</td><td>${row.meanStepMs.toFixed(4)}</td><td>${Number(row.stddev || 0).toFixed(4)}</td><td>${row.repeatMin.toFixed(4)}</td><td>${row.repeatMax.toFixed(4)}</td><td>${row.repeatP05.toFixed(4)}</td><td>${row.repeatP95.toFixed(4)}</td><td>${row.speedup.toFixed(2)}</td><td>${row.efficiency.toFixed(2)}</td><td>${Number(row.realtimeRatio || 0).toFixed(2)}</td></tr>`,
    )
    .join('')}
  </table></section>
  <section><h2>Оптимальное число потоков по категориям</h2>
  <table><tr><th>Сцена</th><th>Тела</th><th>Workers</th><th>Median ms</th><th>Speedup vs 1</th><th>Sim/real @ 320 Hz</th></tr>
  ${optimalByCategory
    .map(
      (row) =>
        `<tr><td>${row.scenario}</td><td>${row.bodies}</td><td>${row.workers}</td><td>${row.meanStepMs.toFixed(4)}</td><td>${row.speedupVs1.toFixed(2)}</td><td>${Number(row.realtimeRatio || 0).toFixed(2)}</td></tr>`,
    )
    .join('')}
  </table></section>
  ${svgLineChart('Фактическая скорость симуляции относительно целевой частоты', freqSeries, 'Hz', 'sim/real')}
  ${svgLineChart('Стоимость дополнительных подшагов', substepSeries, 'substeps', 'median mean step ms')}
  <section><h2>Частота и подшаги, 600 тел</h2>
  <table><tr><th>Hz</th><th>Substeps</th><th>Median ms</th><th>Stddev</th><th>Sim/real</th><th>OK</th></tr>
  ${freqTests
    .slice()
    .sort((a, b) => a.hz - b.hz || a.substeps - b.substeps)
    .map((test) => {
      const stats = repeatStats(test);
      return `<tr><td>${test.hz}</td><td>${test.substeps}</td><td>${test.meanStepMs.toFixed(4)}</td><td>${Number(test.meanStepMsStddev || 0).toFixed(4)}</td><td>${ratioFromMedian(test).toFixed(2)}</td><td class="${test.correctnessPassed ? 'ok' : 'bad'}">${test.correctnessPassed ? 'PASS' : 'FAIL'}</td></tr>`;
    })
    .join('')}
  </table></section>
  ${svgLineChart('Активные тела на протяжении sleeping-тестов', sleepSeries, 'step', 'awake bodies')}
  <section><h2>Sleeping и активные тела</h2>
  <p class="note">Полностью уснувшая сцена не используется как оценка активной физики. Смотрите awake min/max и график по шагам.</p>
  <table><tr><th>Сцена</th><th>Sleep</th><th>Awake min</th><th>Awake max</th><th>Awake end</th><th>Median ms</th><th>Active ms</th><th>Asleep ms</th><th>Stddev</th></tr>
  ${sleepTests
    .map((test, index) => {
      const cost = awakeCost(sleepSamples[index]);
      return `<tr><td>${test.scenario}</td><td>${test.sleeping}</td><td>${test.awakeMin}</td><td>${test.awakeMax}</td><td>${test.awakeBodies}</td><td>${test.meanStepMs}</td><td>${cost.activeMean == null ? 'n/a' : cost.activeMean.toFixed(5)}</td><td>${cost.asleepMean == null ? 'n/a' : cost.asleepMean.toFixed(5)}</td><td>${Number(test.meanStepMsStddev || 0).toFixed(5)}</td></tr>`;
    })
    .join('')}
  </table></section>
  ${svgLineChart('Туннелирование: 1 = тела прошли друг сквозь друга', tunnelSeries, 'Hz', 'tunneled')}
  <section><h2>Проверки туннелирования</h2>
  <table><tr><th>Сцена</th><th>Hz</th><th>CCD</th><th>Contact</th><th>Tunneled</th><th>Penetration</th><th>Min separation</th><th>OK</th></tr>
  ${tunnelTests
    .slice()
    .sort((a, b) => String(a.scenario).localeCompare(String(b.scenario)) || a.hz - b.hz || Number(a.ccd) - Number(b.ccd))
    .map(
      (test) =>
        `<tr><td>${test.scenario}</td><td>${test.hz}</td><td>${test.ccd}</td><td>${test.hadContact}</td><td>${test.tunneled}</td><td>${test.maxPenetration}</td><td>${test.minSeparation}</td><td class="${test.correctnessPassed ? 'ok' : 'bad'}">${test.correctnessPassed ? 'PASS' : 'FAIL'}</td></tr>`,
    )
    .join('')}
  </table></section>
  <section><h2>Рекомендуемые конфигурации</h2>
  <p class="note">Для средних и больших сцен указан измеренный realtime ratio при 320 Гц. Максимальная частота без realtime-запаса не экстраполируется.</p>
  <table><tr><th>Класс</th><th>Тела</th><th>Dense workers</th><th>Dense ms</th><th>Dense sim/real @320</th><th>Motion workers</th><th>Drag workers</th><th>Макс. Hz 600 тел / 4 substeps при ratio≥1</th></tr>
  ${recommendations
    .map(
      (row) =>
        `<tr><td>${row.size}</td><td>${row.bodies}</td><td>${row.denseWorkers}</td><td>${row.denseMeanStepMs.toFixed(4)}</td><td>${Number(row.denseRealtimeRatioAt320 || 0).toFixed(2)}</td><td>${row.motionWorkers}</td><td>${row.dragWorkers}</td><td>${row.measuredMaxRealtimeHzAt4Substeps600Bodies ?? 'не измерялось для этого размера'}</td></tr>`,
    )
    .join('')}
  </table></section>
  <section><h2>Ограничения CCD Box2D 3.2</h2>
  <ul>
    <li>Непрерывная проверка включается только для динамического тела, если движение за шаг больше <code>safetyFactor * minExtent</code>. Значение по умолчанию 0.5.</li>
    <li>Обычные, не-bullet тела выполняют CCD только против static-геометрии.</li>
    <li>Динамика против динамики и против kinematic требует флага <code>isBullet</code>. Песочница этот флаг не ставит.</li>
    <li>Пуля не выполняет CCD против другой пули.</li>
    <li>CCD пропускается для спящих тел и для тел ниже порога сна, если sleeping включён.</li>
    <li>Начальное перекрытие не считается непрерывным столкновением.</li>
    <li>Сенсоры не останавливают тело через CCD.</li>
  </ul></section>
  </body></html>`;

  writeFileSync(path.join(runDir, 'research.html'), html);
  writeFileSync(
    path.join(runDir, 'research-summary.json'),
    JSON.stringify(
      {
        metadata: {
          date: metadata.date,
          cpuModel: metadata.cpuModel,
          logicalProcessors: metadata.logicalProcessors,
          box2dVersion: metadata.box2dVersion,
          buildConfig: metadata.buildConfig,
          suite: metadata.suite,
        },
        methodology: {
          aggregation: 'median of repeats',
          repeats: tests[0] ? tests[0].repeats : 0,
          speedupBaseline: '1 worker of the same scene',
        },
        efficiencyRows,
        optimalByCategory,
        recommendations,
        sleepTests,
        tunnelTests,
        freqTests,
      },
      null,
      2,
    ),
  );
  return path.join(runDir, 'research.html');
}

if (process.argv[1] && process.argv[1].endsWith('write-research-report.mjs')) {
  const runDir = process.argv[2];
  if (!runDir || !existsSync(path.join(runDir, 'summary.json'))) {
    console.error('Укажите каталог запуска с summary.json');
    process.exit(1);
  }
  console.log(writeResearchReport(runDir));
}
