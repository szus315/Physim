import { useEffect, useRef, type PointerEvent, type ReactNode } from 'react';
import { hoverClusterHold, hoverClusterKeep, hoverClusterLeave, hoverClusterRelease } from './hoverCluster';

export interface FloatingDialogProps {
  windowId: string;
  title: string;
  open: boolean;
  collapsed: boolean;
  x: number;
  y: number;
  zIndex: number;
  attached?: boolean;
  bodyId?: number;
  width?: number;
  height?: number;
  resizable?: boolean;
  maximizable?: boolean;
  maximized?: boolean;
  titleIcon?: ReactNode;
  titleExtra?: ReactNode;
  titleSlotRef?: (node: HTMLSpanElement | null) => void;
  minWidth?: number;
  minHeight?: number;
  onClose: () => void;
  onToggleCollapse: () => void;
  onFocus: () => void;
  onMove: (x: number, y: number) => void;
  onResize?: (width: number, height: number) => void;
  onToggleMaximize?: () => void;
  onTitleDragStart?: () => void;
  onShowTarget?: () => void;
  children: ReactNode;
}

function clamp(value: number, min: number, max: number): number {
  return Math.max(min, Math.min(value, max));
}

export function FloatingDialog({
  windowId,
  title,
  open,
  collapsed,
  x,
  y,
  zIndex,
  attached = false,
  bodyId,
  width,
  height,
  resizable = false,
  maximizable = false,
  maximized = false,
  titleIcon,
  titleExtra,
  titleSlotRef,
  minWidth = 320,
  minHeight = 220,
  onClose,
  onToggleCollapse,
  onFocus,
  onMove,
  onResize,
  onToggleMaximize,
  onTitleDragStart,
  onShowTarget,
  children,
}: FloatingDialogProps) {
  const rootRef = useRef<HTMLDivElement | null>(null);
  const posRef = useRef({ x, y });
  posRef.current = { x, y };

  useEffect(() => {
    const el = rootRef.current;
    if (!open || !attached || !el) {
      return;
    }
    const keep = (): void => {
      hoverClusterKeep();
    };
    const leave = (): void => {
      hoverClusterLeave();
    };
    el.addEventListener('pointerenter', keep);
    el.addEventListener('pointerleave', leave);
    return () => {
      el.removeEventListener('pointerenter', keep);
      el.removeEventListener('pointerleave', leave);
    };
  }, [open, attached]);

  useEffect(() => {
    if (!open) {
      return;
    }
    const onResizeWindow = (): void => {
      const el = rootRef.current;
      if (!el || maximized) {
        return;
      }
      const maxX = Math.max(3, window.innerWidth - el.offsetWidth - 3);
      const maxY = Math.max(3, window.innerHeight - el.offsetHeight - 3);
      onMove(clamp(posRef.current.x, 3, maxX), clamp(posRef.current.y, 3, maxY));
    };
    window.addEventListener('resize', onResizeWindow);
    return () => window.removeEventListener('resize', onResizeWindow);
  }, [open, onMove, maximized]);

  if (!open) {
    return null;
  }

  const startDrag = (event: PointerEvent<HTMLDivElement>): void => {
    if ((event.target as HTMLElement).closest('button, label, input')) {
      return;
    }
    const el = rootRef.current;
    if (!el) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    onFocus();
    if (maximized) {
      return;
    }
    const rect = el.getBoundingClientRect();
    const dx = event.clientX - rect.left;
    const dy = event.clientY - rect.top;
    const handle = event.currentTarget;
    try {
      handle.setPointerCapture(event.pointerId);
    } catch {
      // Synthetic test events may not own an active pointer.
    }
    let detached = false;
    if (attached) {
      hoverClusterHold();
    }
    const move = (next: globalThis.PointerEvent): void => {
      if (!detached && (Math.abs(next.clientX - event.clientX) > 2 || Math.abs(next.clientY - event.clientY) > 2)) {
        detached = true;
        onTitleDragStart?.();
      }
      const maxX = Math.max(3, window.innerWidth - el.offsetWidth - 3);
      const maxY = Math.max(3, window.innerHeight - el.offsetHeight - 3);
      onMove(clamp(next.clientX - dx, 3, maxX), clamp(next.clientY - dy, 3, maxY));
    };
    const stop = (): void => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', stop);
      window.removeEventListener('pointercancel', stop);
      if (attached) {
        hoverClusterRelease();
      }
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', stop);
    window.addEventListener('pointercancel', stop);
  };

  const startResize = (event: PointerEvent<HTMLDivElement>, edge: 'e' | 's' | 'se'): void => {
    if (!onResize || maximized || collapsed) {
      return;
    }
    const el = rootRef.current;
    if (!el) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    onFocus();
    const startX = event.clientX;
    const startY = event.clientY;
    const startW = el.offsetWidth;
    const startH = el.offsetHeight;
    const move = (next: globalThis.PointerEvent): void => {
      const maxW = Math.max(minWidth, window.innerWidth - posRef.current.x - 3);
      const maxH = Math.max(minHeight, window.innerHeight - posRef.current.y - 3);
      const nextW = edge === 's' ? startW : clamp(startW + next.clientX - startX, minWidth, maxW);
      const nextH = edge === 'e' ? startH : clamp(startH + next.clientY - startY, minHeight, maxH);
      onResize(nextW, nextH);
    };
    const stop = (): void => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', stop);
      window.removeEventListener('pointercancel', stop);
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', stop);
    window.addEventListener('pointercancel', stop);
  };

  const style = maximized
    ? { left: 0, top: 0, width: '100%', height: collapsed ? undefined : '100%', zIndex }
    : {
        left: x,
        top: y,
        zIndex,
        width: width ? `${width}px` : undefined,
        height: !collapsed && height ? `${height}px` : undefined,
      };

  return (
    <div
      ref={rootRef}
      className={`float-dialog${collapsed ? ' collapsed' : ''}${attached ? ' attached' : ''}${maximized ? ' maximized' : ''}${resizable ? ' resizable' : ''}`}
      data-window-id={windowId}
      data-body-id={bodyId ?? ''}
      data-attached={attached ? '1' : '0'}
      data-maximized={maximized ? '1' : '0'}
      style={style}
      onPointerDown={(event) => {
        event.stopPropagation();
        onFocus();
        if (attached) {
          hoverClusterHold();
          const release = (): void => {
            hoverClusterRelease();
            window.removeEventListener('pointerup', release);
            window.removeEventListener('pointercancel', release);
          };
          window.addEventListener('pointerup', release);
          window.addEventListener('pointercancel', release);
        }
      }}
    >
      <div className="float-titlebar" onPointerDown={startDrag}>
        {titleIcon ? <span className="float-title-icon">{titleIcon}</span> : null}
        <strong>{title}</strong>
        {titleSlotRef ? <span className="float-title-slot" ref={titleSlotRef} /> : null}
        {titleExtra}
        {maximizable ? (
          <button type="button" title={maximized ? 'Восстановить' : 'Развернуть'} onClick={onToggleMaximize}>
            {maximized ? '❐' : '□'}
          </button>
        ) : null}
        <button type="button" title="Свернуть" onClick={onToggleCollapse}>
          −
        </button>
        {onShowTarget ? (
          <button type="button" title="Показать объект" onClick={onShowTarget}>
            <svg viewBox="0 0 24 24" aria-hidden="true" width="12" height="12">
              <path d="M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12z" fill="none" stroke="currentColor" strokeWidth="2" />
              <circle cx="12" cy="12" r="3" fill="none" stroke="currentColor" strokeWidth="2" />
            </svg>
          </button>
        ) : null}
        <button type="button" className="float-close" title="Закрыть" onClick={onClose}>
          ×
        </button>
      </div>
      <div className="float-body">{children}</div>
      {resizable && !maximized && !collapsed ? (
        <>
          <div className="float-resize e" onPointerDown={(event) => startResize(event, 'e')} />
          <div className="float-resize s" onPointerDown={(event) => startResize(event, 's')} />
          <div className="float-resize se" onPointerDown={(event) => startResize(event, 'se')} />
        </>
      ) : null}
    </div>
  );
}
