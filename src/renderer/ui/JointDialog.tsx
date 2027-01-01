import type { JointPatch } from '../commands/SimulationCommands';
import { jointKindName } from '../editor/jointPose';
import { degToRad, radToDeg, radToRpm, rpmToRad } from '../editor/jointUnits';
import type { StaticJoint } from '../protocol';
import { Checkbox } from './Checkbox';
import { ColorPicker } from './ColorPicker';
import { PropertyField } from './PropertyField';
import { hexToRgb, rgbToHex } from './bodyArea';
import { formatLength, formatUiNumber, formatUiReadonly } from './formatNumber';

const UNLIMITED = 1e20;

export function jointDialogTitle(joint: StaticJoint): string {
  const kind = jointKindName(joint.kind);
  if (kind === 'weld') {
    return 'Склейка';
  }
  if (kind === 'distance') {
    return 'Пружина';
  }
  if (kind === 'prismatic') {
    return 'Направляющая';
  }
  if (kind === 'wheel') {
    return 'Подвеска';
  }
  if (kind === 'coupling') {
    return 'Муфта';
  }
  if (kind === 'belt') {
    return 'Ременная передача';
  }
  return 'Шарнир';
}

export function JointDialogBody({
  joint,
  currentLength,
  stiffnessNm,
  beltInfo,
  actualRpm,
  targetRpm,
  commonOnly = false,
  groupCount = 1,
  onPatch,
}: {
  joint: StaticJoint;
  currentLength?: number;
  stiffnessNm?: number | null;
  actualRpm?: number | null;
  targetRpm?: number | null;
  beltInfo?: {
    radiusA: number;
    radiusB: number;
    ratio: number;
    omegaA: number;
    omegaB: number;
    slip: number;
    speedError?: number;
    phaseErrorDeg?: number;
    rigidSync?: boolean;
  } | null;
  commonOnly?: boolean;
  groupCount?: number;
  onPatch: (patch: JointPatch) => void;
}) {
  const kind = jointKindName(joint.kind);
  const angularMotor = kind === 'revolute' || kind === 'wheel';
  const springLimited = Math.abs(joint.lowerSpringForce) < UNLIMITED || Math.abs(joint.upperSpringForce) < UNLIMITED;
  return (
    <>
      <p className="hint">
        {groupCount > 1
          ? `Соединения · ${groupCount}`
          : `${jointDialogTitle(joint)} · id ${joint.id} · тела ${joint.bodyA === 0 ? 'мир' : joint.bodyA} — ${joint.bodyB === 0 ? 'мир' : joint.bodyB}`}
      </p>
      <Checkbox checked={joint.collideConnected} onChange={(collideConnected) => onPatch({ collideConnected })}>
        Столкновение соединённых тел
      </Checkbox>
      <ColorPicker value={rgbToHex(joint.color)} onChange={(hex) => onPatch({ color: hexToRgb(hex) })} />
      <PropertyField
        label="Толщина"
        value={joint.displayWidth}
        min={0.4}
        sliderMax={6}
        field="displayWidth"
        onChange={(displayWidth) => onPatch({ displayWidth })}
      />
      {commonOnly ? <p className="hint">Типоспецифичные параметры доступны только для группы одного типа.</p> : null}
      {!commonOnly && kind === 'weld' ? (
        <>
          <PropertyField label="Линейная жёсткость" unit="Гц" value={joint.linearHertz} min={0} sliderMax={20} field="linearHertz" onChange={(linearHertz) => onPatch({ linearHertz })} />
          <PropertyField label="Линейное демпфирование" value={joint.linearDampingRatio} min={0} sliderMax={2} field="linearDamping" onChange={(linearDampingRatio) => onPatch({ linearDampingRatio })} />
          <PropertyField label="Угловая жёсткость" unit="Гц" value={joint.angularHertz} min={0} sliderMax={20} field="angularHertz" onChange={(angularHertz) => onPatch({ angularHertz })} />
          <PropertyField label="Угловое демпфирование" value={joint.angularDampingRatio} min={0} sliderMax={2} field="angularDamping" onChange={(angularDampingRatio) => onPatch({ angularDampingRatio })} />
        </>
      ) : null}
      {!commonOnly && kind === 'distance' ? (
        <>
          <PropertyField label="Длина покоя" length value={joint.restLength} min={0.05} sliderMax={10} field="restLength" onChange={(restLength) => onPatch({ restLength })} />
          {currentLength !== undefined ? (
            <p className="hint">
              Текущая длина {formatLength(currentLength)} · {currentLength >= joint.restLength ? 'растяжение' : 'сжатие'}{' '}
              {formatLength(Math.abs(currentLength - joint.restLength))}
            </p>
          ) : null}
          <Checkbox checked={joint.enableSpring} onChange={(enableSpring) => onPatch({ enableSpring })}>
            Упругость
          </Checkbox>
          {joint.enableSpring ? (
            <>
              <PropertyField label="Частота" unit="Гц" value={joint.hertz} min={0} sliderMax={20} field="hertz" onChange={(hertz) => onPatch({ hertz })} />
              {stiffnessNm !== undefined && stiffnessNm !== null ? (
                <>
                  <PropertyField
                    label="Эквивалентная жёсткость"
                    unit="Н/м"
                    value={stiffnessNm}
                    min={0}
                    sliderMax={Math.max(200, stiffnessNm * 2)}
                    field="stiffnessNm"
                    step={1}
                    integer
                    onChange={(next) => onPatch({ stiffnessNm: next })}
                  />
                  <p className="hint">Н/м зависит от текущей эффективной массы вдоль оси и меняется вместе с массой и точками крепления. Сохраняется частота.</p>
                </>
              ) : (
                <p className="hint">Эквивалентная жёсткость недоступна: недостаточно данных о массах тел.</p>
              )}
              <PropertyField label="Демпфирование" value={joint.dampingRatio} min={0} sliderMax={2} field="damping" onChange={(dampingRatio) => onPatch({ dampingRatio })} />
              <Checkbox
                checked={springLimited}
                onChange={(enabled) =>
                  onPatch(enabled ? { lowerSpringForce: -200, upperSpringForce: 200 } : { lowerSpringForce: -1e30, upperSpringForce: 1e30 })
                }
              >
                Ограничение силы пружины
              </Checkbox>
              {springLimited ? (
                <>
                  <PropertyField label="Мин. сила пружины" unit="Н" value={joint.lowerSpringForce} sliderMin={-800} sliderMax={0} step={1} integer field="lowerSpringForce" onChange={(lowerSpringForce) => onPatch({ lowerSpringForce })} />
                  <PropertyField label="Макс. сила пружины" unit="Н" value={joint.upperSpringForce} sliderMin={0} sliderMax={800} step={1} integer field="upperSpringForce" onChange={(upperSpringForce) => onPatch({ upperSpringForce })} />
                </>
              ) : null}
              <Checkbox checked={joint.enableLimit} onChange={(enableLimit) => onPatch({ enableLimit })}>
                Ограничение длины
              </Checkbox>
              {joint.enableLimit ? (
                <>
                  <PropertyField label="Мин. длина" length value={joint.lowerLimit} min={0.05} sliderMax={10} field="minLength" onChange={(lowerLimit) => onPatch({ lowerLimit })} />
                  <PropertyField label="Макс. длина" length value={joint.upperLimit} min={0.05} sliderMax={10} field="maxLength" onChange={(upperLimit) => onPatch({ upperLimit })} />
                </>
              ) : null}
              <Checkbox checked={joint.enableMotor} onChange={(enableMotor) => onPatch({ enableMotor })}>
                Линейный привод
              </Checkbox>
              {joint.enableMotor ? (
                <>
                  <PropertyField label="Скорость" unit="м/с" value={joint.motorSpeed} sliderMin={-8} sliderMax={8} field="motorSpeed" onChange={(motorSpeed) => onPatch({ motorSpeed })} />
                  <PropertyField label="Макс. сила мотора" unit="Н" value={joint.maxMotorForce} min={0} sliderMax={400} step={1} integer field="maxForce" onChange={(maxMotorForce) => onPatch({ maxMotorForce })} />
                </>
              ) : null}
            </>
          ) : (
            <p className="hint">Жёсткая тяга: ограничение, привод и сила пружины отключены решателем.</p>
          )}
        </>
      ) : null}
      {!commonOnly && (kind === 'coupling' || kind === 'belt') ? (
        <>
          <Checkbox checked={joint.enableMotor} onChange={(enableMotor) => onPatch({ enableMotor })}>
            Передача включена
          </Checkbox>
          <Checkbox checked={joint.rigidSync} onChange={(rigidSync) => onPatch({ rigidSync })}>
            Жёсткая синхронизация
          </Checkbox>
          {joint.rigidSync ? (
            <p className="hint">Сохраняется отношение углов. Пользовательского ограничения силы нет.</p>
          ) : null}
          <PropertyField
            label={kind === 'coupling' ? 'Макс. момент' : 'Макс. сила'}
            unit={kind === 'coupling' ? 'Н·м' : 'Н'}
            value={joint.maxMotorForce}
            min={0}
            sliderMax={400}
            step={1}
            integer
            disabled={joint.rigidSync}
            field="transmissionLimit"
            onChange={(maxMotorForce) => onPatch({ maxMotorForce })}
          />
          {beltInfo ? (
            <p className="hint">
              {kind === 'belt'
                ? `Радиусы ${formatLength(beltInfo.radiusA)} / ${formatLength(beltInfo.radiusB)} · отношение ${formatUiReadonly(beltInfo.ratio)} · ω ${formatUiReadonly(beltInfo.omegaA)} / ${formatUiReadonly(beltInfo.omegaB)} рад/с · скольжение ${formatUiReadonly(beltInfo.slip)} м/с`
                : `Ошибка скорости ${formatUiReadonly(beltInfo.speedError ?? 0)} рад/с`}
              {joint.rigidSync ? ` · ошибка фазы ${formatUiReadonly(beltInfo.phaseErrorDeg ?? 0)}°` : ''}
            </p>
          ) : null}
        </>
      ) : null}
      {!commonOnly && (kind === 'revolute' || kind === 'prismatic' || kind === 'wheel') ? (
        <>
          <Checkbox checked={joint.enableLimit} onChange={(enableLimit) => onPatch({ enableLimit })}>
            {kind === 'revolute' ? 'Ограничение угла' : 'Ограничение хода'}
          </Checkbox>
          {joint.enableLimit ? (
            <>
              <PropertyField
                label={kind === 'revolute' ? 'Мин. угол' : 'Мин. ход'}
                unit={kind === 'revolute' ? '°' : undefined}
                length={kind !== 'revolute'}
                value={kind === 'revolute' ? radToDeg(joint.lowerLimit) : joint.lowerLimit}
                sliderMin={kind === 'revolute' ? -178 : -4}
                sliderMax={kind === 'revolute' ? 178 : 4}
                field="lower"
                onChange={(value) => onPatch({ lowerLimit: kind === 'revolute' ? degToRad(value) : value })}
              />
              <PropertyField
                label={kind === 'revolute' ? 'Макс. угол' : 'Макс. ход'}
                unit={kind === 'revolute' ? '°' : undefined}
                length={kind !== 'revolute'}
                value={kind === 'revolute' ? radToDeg(joint.upperLimit) : joint.upperLimit}
                sliderMin={kind === 'revolute' ? -178 : -4}
                sliderMax={kind === 'revolute' ? 178 : 4}
                field="upper"
                onChange={(value) => onPatch({ upperLimit: kind === 'revolute' ? degToRad(value) : value })}
              />
            </>
          ) : null}
          <Checkbox checked={joint.enableMotor} onChange={(enableMotor) => onPatch({ enableMotor })}>
            Мотор
          </Checkbox>
          {angularMotor ? (
            <Checkbox checked={joint.brake} onChange={(brake) => onPatch({ brake })}>
              Тормоз
            </Checkbox>
          ) : null}
          {joint.enableMotor || joint.brake ? (
            <>
              <PropertyField
                label="Скорость"
                unit={angularMotor ? 'об/мин' : 'м/с'}
                value={angularMotor ? radToRpm(joint.motorSpeed) : joint.motorSpeed}
                sliderMin={angularMotor ? -1000 : -8}
                sliderMax={angularMotor ? 1000 : 8}
                step={angularMotor ? 1 : 0.1}
                integer={angularMotor}
                field="speed"
                onChange={(value) => onPatch({ motorSpeed: angularMotor ? rpmToRad(value) : value })}
              />
              <PropertyField
                label={angularMotor ? 'Макс. момент' : 'Макс. сила'}
                unit={angularMotor ? 'Н·м' : 'Н'}
                value={joint.maxMotorForce}
                min={0}
                sliderMax={angularMotor ? 10000 : 400}
                step={1}
                integer
                field="force"
                onChange={(maxMotorForce) => onPatch({ maxMotorForce })}
              />
              <button type="button" onClick={() => onPatch({ motorSpeed: -joint.motorSpeed })}>
                Обратное направление
              </button>
              {angularMotor && actualRpm !== null && actualRpm !== undefined ? (
                <p className="hint">
                  Фактическая относительная скорость: {formatUiNumber(actualRpm, true)} об/мин
                  {targetRpm !== null && targetRpm !== undefined ? ` · эффективная цель: ${formatUiNumber(targetRpm, true)} об/мин` : ''}
                </p>
              ) : null}
            </>
          ) : null}
          {kind !== 'wheel' ? (
            <Checkbox checked={joint.enableSpring} onChange={(enableSpring) => onPatch({ enableSpring })}>
              Пружина
            </Checkbox>
          ) : (
            <Checkbox checked={joint.enableSpring} onChange={(enableSpring) => onPatch({ enableSpring })}>
              Пружина подвески
            </Checkbox>
          )}
          {joint.enableSpring ? (
            <>
              <PropertyField label="Частота" unit="Гц" value={joint.hertz} min={0} sliderMax={20} field="jointHertz" onChange={(hertz) => onPatch({ hertz })} />
              <PropertyField label="Демпфирование" value={joint.dampingRatio} min={0} sliderMax={2} field="jointDamping" onChange={(dampingRatio) => onPatch({ dampingRatio })} />
            </>
          ) : kind === 'wheel' ? (
            <p className="hint">Пружина подвески выключена.</p>
          ) : null}
        </>
      ) : null}
    </>
  );
}
