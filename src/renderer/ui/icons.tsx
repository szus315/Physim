import type { ReactNode } from 'react';

function Icon({ children }: { children: ReactNode }) {
  return (
    <svg viewBox="0 0 24 24" aria-hidden="true">
      {children}
    </svg>
  );
}

export const Icons = {
  select: (
    <Icon>
      <path d="M5 3l14 11-7 1-3 6z" />
    </Icon>
  ),
  drag: (
    <Icon>
      <path d="M8 13V5a2 2 0 014 0v7-9a2 2 0 014 0v9-6a2 2 0 014 0v10a6 6 0 01-6 6h-2c-3 0-5-3-8-7a2 2 0 013-2l1 2" />
    </Icon>
  ),
  move: (
    <Icon>
      <path d="M12 2v20M2 12h20M9 5l3-3 3 3M9 19l3 3 3-3M5 9l-3 3 3 3M19 9l3 3-3 3" />
    </Icon>
  ),
  rotate: (
    <Icon>
      <path d="M20 9a9 9 0 10-1 9M20 3v6h-6" />
    </Icon>
  ),
  circle: (
    <Icon>
      <circle cx="12" cy="12" r="8" />
    </Icon>
  ),
  box: (
    <Icon>
      <rect x="4" y="4" width="16" height="16" rx="1" />
    </Icon>
  ),
  trash: (
    <Icon>
      <path d="M4 6h16M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7M14 10v7" />
    </Icon>
  ),
  file: (
    <Icon>
      <path d="M6 3h8l5 5v13H6zM14 3v6h5" />
    </Icon>
  ),
  folder: (
    <Icon>
      <path d="M3 19V5h7l3 3h8v11z" />
    </Icon>
  ),
  save: (
    <Icon>
      <path d="M4 3h13l4 4v14H4zM8 3v7h9V3M8 21v-7h9v7" />
    </Icon>
  ),
  settings: (
    <Icon>
      <circle cx="12" cy="12" r="3" />
      <path d="M9 3h6l1 3 3 1 2 5-2 5-3 1-1 3H9l-1-3-3-1-2-5 2-5 3-1z" />
    </Icon>
  ),
  play: (
    <Icon>
      <path d="M7 4l14 8-14 8z" fill="currentColor" stroke="none" />
    </Icon>
  ),
  pause: (
    <Icon>
      <path d="M7 4v16M17 4v16" strokeWidth="4" />
    </Icon>
  ),
  step: (
    <Icon>
      <path d="M5 4l12 8-12 8zM20 4v16" />
    </Icon>
  ),
  fit: (
    <Icon>
      <path d="M3 9V3h6M15 3h6v6M21 15v6h-6M9 21H3v-6" />
    </Icon>
  ),
  info: (
    <Icon>
      <circle cx="12" cy="12" r="9" />
      <path d="M12 11v6M12 7h.01" />
    </Icon>
  ),
};
