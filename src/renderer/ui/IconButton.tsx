import type { ButtonHTMLAttributes, ReactNode } from 'react';

export function IconButton({
  title,
  active,
  children,
  className,
  ...rest
}: ButtonHTMLAttributes<HTMLButtonElement> & { title: string; active?: boolean; children: ReactNode }) {
  return (
    <button type="button" title={title} className={`icon${active ? ' active' : ''}${className ? ` ${className}` : ''}`} {...rest}>
      {children}
    </button>
  );
}
