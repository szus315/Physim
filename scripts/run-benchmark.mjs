import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, writeFileSync, cpSync, rmSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { toolchainEnv } from './find-toolchain.mjs';
import { writeResearchReport } from './write-research-report.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const { env } = toolchainEnv();
const args = process.argv.slice(2);
const outRoot = path.join(root, 'benchmark-results');

function run(command, commandArgs, options = {}) {
  const result = spawnSync(command, commandArgs, {
    stdio: 'inherit',
    cwd: root,
    env,
    ...options,
  });
  if (result.status !== 0) {
    process.exit(result.status ?? 1);
  }
  return result;
}

function findBenchmarkExe() {
  const candidates = [
    path.join(root, 'native', 'build-core', 'Release', 'physim_benchmark.exe'),
    path.join(root, 'native', 'build-core', 'physim_benchmark.exe'),
    path.join(root, 'native', 'build-core', 'physim_benchmark'),
  ];
  return candidates.find((candidate) => existsSync(candidate));
}

function ensureBenchmark() {
  run(process.execPath, [path.join(root, 'scripts', 'build-native.mjs'), '--benchmark']);
  const exe = findBenchmarkExe();
  if (!exe) {
    console.error('Не найден physim_benchmark после сборки.');
    process.exit(1);
  }
  return exe;
}

function readJson(file) {
  return JSON.parse(readFileSync(file, 'utf8'));
}

function latestRunDir() {
  const latestFile = path.join(outRoot, 'latest.txt');
  if (existsSync(latestFile)) {
    return readFileSync(latestFile, 'utf8').trim();
  }
  return '';
}

function compareRuns(baselineDir, currentDir, thresholdPct) {
  const baseline = readJson(path.join(baselineDir, 'summary.json'));
  const current = readJson(path.join(currentDir, 'summary.json'));
  const report = {
    baseline: baselineDir,
    current: currentDir,
    thresholdPct,
    correctnessPassed: Boolean(current.correctnessPassed),
    performanceRegression: false,
    tests: [],
  };

  const keyOf = (test) => `${test.scenario}|${test.bodies}|${test.hz}|${test.workers}`;
  const baseMap = new Map((baseline.tests || []).map((test) => [keyOf(test), test]));

  for (const test of current.tests || []) {
    const prev = baseMap.get(keyOf(test));
    if (!prev) {
      continue;
    }
    const metrics = ['meanStepMs', 'medianStepMs', 'p95StepMs', 'p99StepMs', 'stepsPerSec', 'processMemoryBytes'];
    const row = {
      scenario: test.scenario,
      bodies: test.bodies,
      correctnessPassed: Boolean(test.correctnessPassed),
      metrics: {},
    };
    if (!test.correctnessPassed) {
      report.correctnessPassed = false;
    }
    const micro = test.scenario.startsWith('conservation') || test.scenario === 'stack-stability';
    const realtime = test.scenario === 'realtime-loop';
    for (const metric of metrics) {
      const baselineValue = Number(prev[metric] || 0);
      const currentValue = Number(test[metric] || 0);
      const deltaPct = baselineValue !== 0 ? (100 * (currentValue - baselineValue)) / baselineValue : 0;
      const higherIsWorse = metric !== 'stepsPerSec';
      const signed = higherIsWorse ? deltaPct : -deltaPct;
      const stddev = Number(test.meanStepMsStddev || 0) + Number(prev.meanStepMsStddev || 0);
      const noisePct = metric.includes('StepMs') && baselineValue > 0 ? (100 * stddev) / baselineValue : 0;
      const effective = Math.max(thresholdPct, noisePct);
      const regression = signed > effective;
      const improved = signed < -effective;
      const countsForRegression =
        !micro &&
        ((realtime && metric === 'stepsPerSec') ||
          (!realtime && (metric === 'meanStepMs' || metric === 'medianStepMs' || metric === 'stepsPerSec')));
      if (regression && countsForRegression) {
        report.performanceRegression = true;
      }
      row.metrics[metric] = {
        baseline: baselineValue,
        current: currentValue,
        deltaPct,
        noisePct,
        verdict: regression ? 'regression' : improved ? 'improvement' : 'noise',
      };
    }
    report.tests.push(row);
  }

  const reportPath = path.join(currentDir, 'compare.json');
  writeFileSync(reportPath, JSON.stringify(report, null, 2));
  console.log(
    `PHYSIM_COMPARE baseline=${baselineDir} current=${currentDir} correctness=${report.correctnessPassed ? 'PASS' : 'FAIL'} regression=${report.performanceRegression ? 'YES' : 'NO'}`,
  );
  for (const test of report.tests) {
    const mean = test.metrics.meanStepMs;
    console.log(
      `COMPARE scenario=${test.scenario} bodies=${test.bodies} mean_delta_pct=${mean.deltaPct.toFixed(2)} verdict=${mean.verdict} correctness=${test.correctnessPassed ? 'PASS' : 'FAIL'}`,
    );
  }
  console.log(`COMPARE_REPORT ${reportPath}`);
  if (!report.correctnessPassed) {
    process.exit(1);
  }
  if (report.performanceRegression && args.includes('--fail-on-regression')) {
    process.exit(2);
  }
}

mkdirSync(outRoot, { recursive: true });

if (args.includes('--compare')) {
  const baseline = args.includes('--baseline') ? args[args.indexOf('--baseline') + 1] : path.join(outRoot, 'baseline');
  const current = args.includes('--current') ? args[args.indexOf('--current') + 1] : latestRunDir();
  const threshold = args.includes('--threshold') ? Number(args[args.indexOf('--threshold') + 1]) : 10;
  if (!existsSync(path.join(baseline, 'summary.json')) || !current || !existsSync(path.join(current, 'summary.json'))) {
    console.error('Нужны baseline/summary.json и текущий summary.json. Сначала выполните benchmark и сохраните baseline.');
    process.exit(1);
  }
  compareRuns(baseline, current, threshold);
  process.exit(0);
}

const exe = ensureBenchmark();
const forwarded = [];
if (args.includes('--research')) {
  forwarded.push('--research');
} else if (args.includes('--research-quick')) {
  forwarded.push('--research-quick');
} else if (args.includes('--full')) {
  forwarded.push('--full');
} else if (args.includes('--scenario') || args.includes('--bodies') || args.includes('--realtime')) {
  forwarded.push(...args.filter((arg) => arg !== '--save-baseline'));
} else {
  forwarded.push('--quick');
}
for (const arg of args) {
  if (arg === '--quick' || arg === '--full' || arg === '--research' || arg === '--research-quick' || arg === '--save-baseline' || forwarded.includes(arg)) {
    continue;
  }
  if (!forwarded.includes(arg)) {
    forwarded.push(arg);
  }
}
if (!forwarded.includes('--out')) {
  forwarded.push('--out', outRoot);
}

const result = spawnSync(exe, forwarded, { stdio: 'inherit', cwd: root, env });
if (result.status !== 0) {
  process.exit(result.status ?? 1);
}

const latest = latestRunDir();
if (args.includes('--research') || args.includes('--research-quick')) {
  const report = writeResearchReport(latest);
  console.log(`RESEARCH_REPORT ${report}`);
}

const saveBaseline = args.includes('--save-baseline') || !existsSync(path.join(outRoot, 'baseline', 'summary.json'));
if (saveBaseline && !args.includes('--scenario') && !args.includes('--research') && !args.includes('--research-quick')) {
  const baseline = path.join(outRoot, 'baseline');
  rmSync(baseline, { recursive: true, force: true });
  mkdirSync(baseline, { recursive: true });
  for (const file of ['summary.json', 'timeline.csv', 'metadata.json', 'report.html']) {
    cpSync(path.join(latest, file), path.join(baseline, file));
  }
  console.log(`BASELINE ${baseline}`);
}
