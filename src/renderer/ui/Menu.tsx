import {
  createContext,
  useContext,
  useEffect,
  useLayoutEffect,
  useRef,
  useState,
  type ReactNode,
} from 'react';
import { hoverClusterKeep, hoverClusterLeave, setHoverClusterIdleHandler } from './hoverCluster';

interface MenuApi {
  close: () => void;
  onHoverAttach?: (attachId: string, item: HTMLElement) => void;
  onHoverPlain?: () => void;
}

const MenuContext = createContext<MenuApi | null>(null);

export function Menu({
  x,
  y,
  zIndex = 40,
  onClose,
  onHoverAttach,
  onHoverPlain,
  onHoverIdle,
  hoverCluster = false,
  children,
}: {
  x: number;
  y: number;
  zIndex?: number;
  onClose: () => void;
  onHoverAttach?: (attachId: string, item: HTMLElement) => void;
  onHoverPlain?: () => void;
  onHoverIdle?: () => void;
  hoverCluster?: boolean;
  children: ReactNode;
}) {
  const ref = useRef<HTMLDivElement | null>(null);
  const [pos, setPos] = useState({ x, y });

  useLayoutEffect(() => {
    const el = ref.current;
    if (!el) {
      return;
    }
    const left = Math.max(4, Math.min(x, window.innerWidth - el.offsetWidth - 5));
    const top = Math.max(4, Math.min(y, window.innerHeight - el.offsetHeight - 5));
    setPos({ x: left, y: top });
  }, [x, y, children]);

  useEffect(() => {
    const onKey = (event: KeyboardEvent): void => {
      if (event.key === 'Escape') {
        onClose();
      }
    };
    const onPointerDown = (event: PointerEvent): void => {
      const target = event.target;
      if (target instanceof Element && (target.closest('.menu') || target.closest('.float-dialog.attached'))) {
        return;
      }
      onClose();
    };
    window.addEventListener('keydown', onKey);
    window.addEventListener('pointerdown', onPointerDown);
    return () => {
      window.removeEventListener('keydown', onKey);
      window.removeEventListener('pointerdown', onPointerDown);
    };
  }, [onClose]);

  useEffect(() => {
    if (!hoverCluster) {
      return;
    }
    setHoverClusterIdleHandler(() => onHoverIdle?.());
    const el = ref.current;
    const keep = (): void => {
      hoverClusterKeep();
    };
    const leave = (): void => {
      hoverClusterLeave();
    };
    el?.addEventListener('pointerenter', keep);
    el?.addEventListener('pointerleave', leave);
    return () => {
      el?.removeEventListener('pointerenter', keep);
      el?.removeEventListener('pointerleave', leave);
      setHoverClusterIdleHandler(null);
    };
  }, [hoverCluster, onHoverIdle]);

  return (
    <MenuContext.Provider value={{ close: onClose, onHoverAttach, onHoverPlain }}>
      <div
        ref={ref}
        className="float-panel menu"
        style={{ left: pos.x, top: pos.y, zIndex }}
        onPointerDown={(event) => event.stopPropagation()}
      >
        {children}
      </div>
    </MenuContext.Provider>
  );
}

export function MenuItem({
  icon,
  shortcut,
  disabled,
  attachId,
  onSelect,
  children,
}: {
  icon?: ReactNode;
  shortcut?: string;
  disabled?: boolean;
  attachId?: string;
  onSelect?: () => void;
  children: ReactNode;
}) {
  const menu = useContext(MenuContext);
  return (
    <button
      type="button"
      className="menu-item"
      disabled={disabled}
      data-attach={attachId}
      onPointerEnter={(event) => {
        if (attachId) {
          menu?.onHoverAttach?.(attachId, event.currentTarget);
        } else {
          menu?.onHoverPlain?.();
        }
      }}
      onMouseEnter={(event) => {
        if (attachId) {
          menu?.onHoverAttach?.(attachId, event.currentTarget);
        } else {
          menu?.onHoverPlain?.();
        }
      }}
      onClick={() => {
        if (disabled) {
          return;
        }
        onSelect?.();
        if (!attachId) {
          menu?.close();
        }
      }}
    >
      {icon ? <span className="glyph">{icon}</span> : null}
      <span className="menu-label">{children}</span>
      {shortcut ? <span className="shortcut">{shortcut}</span> : null}
      {attachId ? <span className="arrow">›</span> : null}
    </button>
  );
}

export function MenuSeparator() {
  return <div className="menu-sep" />;
}

export function Submenu({
  icon,
  label,
  children,
}: {
  icon?: ReactNode;
  label: string;
  children: ReactNode;
}) {
  const ref = useRef<HTMLDivElement | null>(null);
  const subRef = useRef<HTMLDivElement | null>(null);
  const [open, setOpen] = useState(false);
  const [flip, setFlip] = useState(false);
  const [shiftY, setShiftY] = useState(0);
  const menu = useContext(MenuContext);
  const menuHoverPlain = (): void => {
    menu?.onHoverPlain?.();
  };

  useLayoutEffect(() => {
    if (!open) {
      return;
    }
    const branch = ref.current;
    const sub = subRef.current;
    if (!branch || !sub) {
      return;
    }
    const rect = branch.getBoundingClientRect();
    setFlip(rect.right + sub.offsetWidth + 8 > window.innerWidth);
    const overflow = rect.top + sub.offsetHeight + 8 - window.innerHeight;
    setShiftY(overflow > 0 ? -overflow : 0);
  }, [open, children]);

  return (
    <div
      ref={ref}
      className={`menu-branch${open ? ' open' : ''}`}
      onPointerEnter={() => {
        setOpen(true);
        menuHoverPlain();
      }}
      onMouseEnter={() => {
        setOpen(true);
        menuHoverPlain();
      }}
      onPointerLeave={() => setOpen(false)}
      onMouseLeave={() => setOpen(false)}
    >
      <button type="button" className="menu-item">
        {icon ? <span className="glyph">{icon}</span> : null}
        <span className="menu-label">{label}</span>
        <span className="arrow">›</span>
      </button>
      {open ? (
        <div
          ref={subRef}
          className={`float-panel menu submenu${flip ? ' flip' : ''}`}
          style={{ top: shiftY }}
        >
          {children}
        </div>
      ) : null}
    </div>
  );
}
