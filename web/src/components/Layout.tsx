import { useEffect, useState, type ReactNode } from 'react';
import { Link, NavLink } from 'react-router';
import { IconMoon, IconSun } from './icons';

export function ThemeToggle() {
  const [dark, setDark] = useState(() => document.documentElement.classList.contains('dark'));
  useEffect(() => {
    document.documentElement.classList.toggle('dark', dark);
    try {
      localStorage.setItem('theme', dark ? 'dark' : 'light');
    } catch {
      /* almacenamiento no disponible: el tema solo dura esta visita */
    }
  }, [dark]);
  return (
    <button className="btn-ghost px-2" onClick={() => setDark((d) => !d)} aria-label={dark ? 'Cambiar a modo claro' : 'Cambiar a modo oscuro'} title={dark ? 'Modo claro' : 'Modo oscuro'}>
      {dark ? <IconSun className="size-5" /> : <IconMoon className="size-5" />}
    </button>
  );
}

/** Marca en texto condensado, como el rótulo de una retransmisión. */
export function Brand() {
  return (
    <Link to="/" className="display flex items-center gap-2.5 leading-none" aria-label="Inicio">
      <span className="h-7 w-1.5 bg-gold-500" aria-hidden />
      <span className="whitespace-nowrap text-[22px] font-extrabold sm:text-[26px]">Carreras</span>
      <span className="whitespace-nowrap text-[17px] font-semibold text-neutral-500 sm:text-[20px] dark:text-tv-300">Telemetría</span>
    </Link>
  );
}

export function PublicLayout({ children, banner }: { children: ReactNode; banner?: ReactNode }) {
  const nav = ({ isActive }: { isActive: boolean }) =>
    `display border-b-[3px] px-1 py-2 text-[16px] font-semibold ${
      isActive ? 'border-gold-500 text-neutral-900 dark:text-white' : 'border-transparent text-neutral-500 hover:text-neutral-900 dark:text-tv-300 dark:hover:text-white'
    }`;
  return (
    <div className="flex min-h-full flex-col">
      <header className="sticky top-0 z-[1100] border-b border-neutral-200 bg-white dark:border-tv-700 dark:bg-tv-950">
        <div className="mx-auto flex max-w-[1600px] items-center justify-between gap-4 px-4 py-2">
          <Brand />
          <nav className="flex items-center gap-5" aria-label="Principal">
            <NavLink to="/" end className={nav}>
              Carreras
            </NavLink>
            <NavLink to="/admin" className={nav}>
              <span className="hidden sm:inline">Organizadores</span>
              <span className="sm:hidden">Panel</span>
            </NavLink>
            <ThemeToggle />
          </nav>
        </div>
      </header>
      {banner}
      <main className="flex-1">{children}</main>
      <footer className="border-t border-neutral-200 px-4 py-4 dark:border-tv-800">
        <div className="mx-auto flex max-w-[1600px] flex-wrap justify-between gap-2 text-xs text-neutral-500 dark:text-tv-300">
          <span className="display font-semibold">Carreras Telemetría</span>
          <span>Mapas © colaboradores de OpenStreetMap</span>
        </div>
      </footer>
    </div>
  );
}
