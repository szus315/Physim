import {
  autocompletion,
  snippetCompletion,
  type Completion,
  type CompletionContext,
  type CompletionResult,
} from '@codemirror/autocomplete';
import { hoverTooltip, showTooltip, type Tooltip } from '@codemirror/view';
import { linter, type Diagnostic } from '@codemirror/lint';
import { Prec, type EditorState } from '@codemirror/state';
import {
  findMember,
  handlersForOwner,
  membersForType,
  ownerParamName,
  ownerTypeName,
  type ApiMember,
  type ApiTypeName,
} from './apiCatalog';
import type { ScriptGlobalDeclUi, ScriptOwnerKindName } from './types';

export interface ScriptAssistContext {
  ownerKind: ScriptOwnerKindName;
  source: string;
  catalogSources: string[];
  declaredGlobals: ScriptGlobalDeclUi[];
  runtimeGlobals: string[];
}

const IDENT = /[A-Za-z_$][\w$]*/;

function scanAssigned(source: string, root: 'global' | 'state'): string[] {
  const names = new Set<string>();
  const pattern = new RegExp(`\\b${root}\\.(${IDENT.source})\\s*=`, 'g');
  let match: RegExpExecArray | null;
  while ((match = pattern.exec(source))) {
    names.add(match[1]);
  }
  return [...names];
}

export function collectGlobalNames(ctx: ScriptAssistContext): string[] {
  const names = new Set<string>(['tick', 'dt', 'time', 'hz', 'timeScale']);
  for (const decl of ctx.declaredGlobals) {
    names.add(decl.name);
  }
  for (const source of [ctx.source, ...ctx.catalogSources]) {
    for (const name of scanAssigned(source, 'global')) {
      names.add(name);
    }
  }
  for (const name of ctx.runtimeGlobals) {
    names.add(name);
  }
  return [...names];
}

export function collectStateNames(source: string): string[] {
  return scanAssigned(source, 'state');
}

function enclosingHandler(source: string, pos: number): { name: string; params: string[] } | null {
  const before = source.slice(0, pos);
  const match = [...before.matchAll(/function\s+(on[A-Za-z]+)\s*\(([^)]*)\)/g)].pop();
  if (!match) {
    return null;
  }
  return {
    name: match[1],
    params: match[2]
      .split(',')
      .map((item) => item.trim())
      .filter(Boolean),
  };
}

function typeOfName(name: string, source: string, pos: number, ownerKind: ScriptOwnerKindName): ApiTypeName | null {
  if (name === 'global') return 'global';
  if (name === 'state') return 'state';
  if (name === 'console') return 'console';
  if (name === 'scene') return 'scene';
  if (name === 'body') return 'body';
  if (name === 'figure') return 'figure';
  if (name === 'joint') return 'joint';
  if (name === 'emitter') return 'emitter';
  if (name === 'event') return 'event';
  if (name === 'draft') return 'draft';
  const handler = enclosingHandler(source, pos);
  if (handler) {
    const owner = ownerTypeName(ownerKind);
    if (handler.params[0] === name && (handler.name === 'onStart' || handler.name === 'onStep')) {
      return owner;
    }
    if (handler.name === 'onEmit') {
      if (handler.params[0] === name) return 'emitter';
      if (handler.params[1] === name) return 'draft';
      if (handler.params[2] === name) return 'state';
    }
    if (handler.name.startsWith('onSensor') || handler.name.startsWith('onContact')) {
      if (handler.params[0] === name) return 'figure';
      if (handler.params[1] === name) return 'event';
      if (handler.params[2] === name) return 'state';
    }
    if ((handler.name === 'onStart' || handler.name === 'onStep') && handler.params[1] === name) {
      return 'state';
    }
  }
  const alias = new RegExp(
    `(?:const|let|var)\\s+${name}\\s*=\\s*(scene\\.getBody|scene\\.getFigure|scene\\.getJoint|scene\\.getEmitter|event\\.otherBody|event\\.otherFigure|event\\.body|event\\.figure|${ownerParamName(ownerKind)}|scene|body|figure|joint|emitter|event|draft|global|state|console)\\b`,
  );
  const found = alias.exec(source);
  if (!found) {
    return null;
  }
  const expr = found[1];
  if (expr === 'scene.getBody' || expr === 'event.otherBody' || expr === 'event.body' || expr === 'body') return 'body';
  if (expr === 'scene.getFigure' || expr === 'event.otherFigure' || expr === 'event.figure' || expr === 'figure') return 'figure';
  if (expr === 'scene.getJoint' || expr === 'joint') return 'joint';
  if (expr === 'scene.getEmitter' || expr === 'emitter') return 'emitter';
  if (expr === 'scene') return 'scene';
  if (expr === 'event') return 'event';
  if (expr === 'draft') return 'draft';
  if (expr === 'global') return 'global';
  if (expr === 'state') return 'state';
  if (expr === 'console') return 'console';
  return typeOfName(expr, source, pos, ownerKind);
}

function memberCompletions(type: ApiTypeName, ctx: ScriptAssistContext, source: string): Completion[] {
  if (type === 'global') {
    return collectGlobalNames(ctx).map((name) => {
      const builtin = ['tick', 'dt', 'time', 'hz', 'timeScale'].includes(name);
      const decl = ctx.declaredGlobals.find((item) => item.name === name);
      return {
        label: name,
        type: 'variable',
        detail: builtin ? 'R number' : decl ? `${decl.type}` : 'runtime',
        info: builtin ? 'Встроенное поле global' : decl ? `Объявлено: ${decl.value}` : 'Пользовательское поле global',
      };
    });
  }
  if (type === 'state') {
    return collectStateNames(source).map((name) => ({
      label: name,
      type: 'variable',
      detail: 'state',
      info: 'Поле состояния из исходника скрипта',
    }));
  }
  return membersForType(type, type === 'joint' ? ctx.ownerKind : undefined).map((member) => memberToCompletion(member));
}

function memberToCompletion(member: ApiMember): Completion {
  const detail = `${member.access} ${member.type}${member.unit ? ` · ${member.unit}` : ''}`;
  if (member.kind === 'method') {
    return {
      label: member.name,
      type: 'function',
      detail,
      info: `${member.signature ?? member.name}\n${member.detail}`,
      apply: `${member.name}()`,
    };
  }
  return {
    label: member.name,
    type: 'property',
    detail,
    info: member.detail,
  };
}

export function completionsAt(source: string, pos: number, ctx: ScriptAssistContext): CompletionResult | null {
  const before = source.slice(0, pos);
  const dotted = before.match(new RegExp(`(${IDENT.source})\\.(${IDENT.source})?$`));
  if (dotted) {
    const type = typeOfName(dotted[1], source, pos, ctx.ownerKind);
    if (!type) {
      return null;
    }
    const from = pos - (dotted[2]?.length ?? 0);
    return { from, options: memberCompletions(type, ctx, source), validFor: IDENT };
  }
  const word = before.match(new RegExp(`(${IDENT.source})$`));
  if (!word) {
    return null;
  }
  const handler = enclosingHandler(source, pos);
  const options: Completion[] = [
    { label: 'global', type: 'variable', detail: 'объект сцены' },
    { label: 'state', type: 'variable', detail: 'состояние экземпляра' },
    { label: 'console', type: 'variable', detail: 'консоль' },
    { label: 'scene', type: 'variable', detail: 'операции сцены' },
    ...(handler?.params ?? []).map((name) => ({ label: name, type: 'variable', detail: 'параметр обработчика' })),
    ...handlersForOwner(ctx.ownerKind).map((handler) =>
      snippetCompletion(handler.snippet.replace('${owner}', ownerParamName(ctx.ownerKind)), {
        label: handler.name,
        type: 'keyword',
        detail: handler.detail,
      }),
    ),
  ];
  return { from: pos - word[1].length, options, validFor: IDENT };
}

function signatureAt(source: string, pos: number, ownerKind: ScriptOwnerKindName): { text: string; from: number } | null {
  const before = source.slice(0, pos);
  const match = before.match(new RegExp(`(${IDENT.source})\\.(${IDENT.source})\\s*\\(([^)]*)$`));
  if (!match) {
    return null;
  }
  const type = typeOfName(match[1], source, pos, ownerKind);
  if (!type || type === 'state' || type === 'global') {
    return null;
  }
  const member = findMember(type, match[2], ownerKind);
  if (!member || member.kind !== 'method') {
    return null;
  }
  return { text: `${member.signature ?? member.name} — ${member.detail}`, from: pos };
}

export function lintKnownApi(source: string, ownerKind: ScriptOwnerKindName): Diagnostic[] {
  const diagnostics: Diagnostic[] = [];
  const pattern = new RegExp(`\\b(${IDENT.source})\\.(${IDENT.source})(\\s*=)?`, 'g');
  let match: RegExpExecArray | null;
  while ((match = pattern.exec(source))) {
    const type = typeOfName(match[1], source, match.index, ownerKind);
    if (!type || type === 'state' || type === 'global') {
      continue;
    }
    const member = findMember(type, match[2]);
    if (!member) {
      diagnostics.push({
        from: match.index,
        to: match.index + match[0].replace(/\s*=$/, '').length,
        severity: 'error',
        message: `У ${type} нет поля ${match[2]}`,
      });
      continue;
    }
    if (match[3] && member.access === 'R') {
      diagnostics.push({
        from: match.index,
        to: match.index + match[1].length + 1 + match[2].length,
        severity: 'error',
        message: `${match[1]}.${match[2]} доступно только для чтения`,
      });
    }
  }
  const handlerPattern = /function\s+(on[A-Za-z]+)\s*\(/g;
  while ((match = handlerPattern.exec(source))) {
    const allowed = handlersForOwner(ownerKind).some((handler) => handler.name === match![1]);
    if (!allowed) {
      diagnostics.push({
        from: match.index,
        to: match.index + match[0].length - 1,
        severity: 'warning',
        message: `Обработчик ${match[1]} не используется типом ${ownerKind}`,
      });
    }
  }
  return diagnostics;
}

export function scriptAssistExtensions(getContext: () => ScriptAssistContext) {
  return [
    Prec.highest(
      autocompletion({
        activateOnTyping: true,
        override: [
          (context: CompletionContext) => {
            const ctx = getContext();
            return completionsAt(context.state.doc.toString(), context.pos, ctx);
          },
        ],
      }),
    ),
    hoverTooltip((view, pos) => {
      const source = view.state.doc.toString();
      const ctx = getContext();
      const line = view.state.doc.lineAt(pos);
      const local = pos - line.from;
      const text = line.text;
      const around = text.slice(Math.max(0, local - 40), local + 40);
      const memberMatch = around.match(new RegExp(`(${IDENT.source})\\.(${IDENT.source})`));
      if (!memberMatch) {
        return null;
      }
      const type = typeOfName(memberMatch[1], source, pos, ctx.ownerKind);
      if (!type) {
        return null;
      }
      if (type === 'global') {
        return {
          pos,
          create: () => ({ dom: hoverDom(`global.${memberMatch[2]}`) }),
        };
      }
      const member = findMember(type, memberMatch[2], ctx.ownerKind);
      if (!member) {
        return null;
      }
      return {
        pos,
        create: () => ({
          dom: hoverDom(`${member.signature ?? member.name}: ${member.type} · ${member.access}\n${member.detail}`),
        }),
      };
    }),
    signatureTooltip(getContext),
    linter((view) => lintKnownApi(view.state.doc.toString(), getContext().ownerKind)),
  ];
}

function hoverDom(text: string): HTMLElement {
  const dom = document.createElement('div');
  dom.className = 'scripts-hover';
  dom.textContent = text;
  return dom;
}

function signatureTooltip(getContext: () => ScriptAssistContext) {
  return showTooltip.compute(['selection', 'doc'], (state: EditorState): Tooltip | null => {
    const pos = state.selection.main.head;
    const found = signatureAt(state.doc.toString(), pos, getContext().ownerKind);
    if (!found) {
      return null;
    }
    return {
      pos,
      above: true,
      create: () => ({ dom: hoverDom(found.text) }),
    };
  });
}
