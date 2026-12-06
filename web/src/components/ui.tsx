import { useEffect, useRef, type ReactNode } from 'react';
import { countryName, FRESHNESS_LABEL, RACE_STATUS_LABEL } from '../lib/format';
import type { Freshness, RaceMode, RaceStatus } from '../lib/types';

/** Bandera SVG (biblioteca flag-icons) con nombre del país accesible. */
export function Flag({ code, className = '' }: { code: string; className?: string }) {
  const c = code.toLowerCase();
  if (!/^[a-z]{2}$/.test(c)) return null;
  return <span className={`fi fi-${c} rounded-[2px] shadow-[0_0_0_1px_rgba(0,0,0,0.15)] ${className}`} role="img" aria-label={countryName(code)} title={countryName(code)} />;
}

const FRESH_COLOR: Record<Freshness, string> = {
  live: 'bg-live',
  delayed: 'bg-delayed',
  stale: 'bg-stale',
  lost: 'bg-lost',
  none: 'bg-slate-400 dark:bg-tv-600',
};

export function FreshnessDot({ f, className = '' }: { f: Freshness; className?: string }) {
  return <span className={`inline-block size-2.5 shrink-0 ${FRESH_COLOR[f]} ${f === 'live' ? 'pulse-dot' : ''} ${className}`} aria-hidden />;
}

/**
 * Estado de la señal. Si no hay posición GPS reciente pero el rastreador sí contactó con el
 * servidor hace poco (latido), se muestra «Conectado · sin GPS» en lugar de «Conexión perdida».
 */
export function FreshnessBadge({ f, detail, seenAt }: { f: Freshness; detail?: string; seenAt?: string | null }) {
  const recentlySeen = !!seenAt && Date.now() - Date.parse(seenAt) < 90_000;
  if (f !== 'live' && f !== 'delayed' && recentlySeen) {
    return (
      <span className="inline-flex items-center gap-1.5 whitespace-nowrap text-xs" title={detail ?? 'El rastreador está conectado, pero aún no tiene posición GPS'}>
        <FreshnessDot f="delayed" />
        <span>Conectado · sin GPS</span>
      </span>
    );
  }
  return (
    <span className="inline-flex items-center gap-1.5 whitespace-nowrap text-xs" title={detail}>
      <FreshnessDot f={f} />
      <span>{FRESHNESS_LABEL[f]}</span>
    </span>
  );
}

/** Rótulo de estado en bloque recto, como los de una retransmisión. */
export function RaceStatusBadge({ status }: { status: RaceStatus }) {
  const cls: Record<RaceStatus, string> = {
    live: 'bg-onair text-white',
    scheduled: 'bg-neutral-900 text-white dark:bg-white dark:text-black',
    finished: 'bg-neutral-200 text-neutral-800 dark:bg-tv-700 dark:text-neutral-100',
    draft: 'bg-neutral-200 text-neutral-800 dark:bg-tv-700 dark:text-neutral-100',
    cancelled: 'bg-neutral-200 text-red-800 dark:bg-tv-700 dark:text-red-300',
  };
  return <span className={`display inline-flex items-center px-2.5 py-1 text-[13px] font-bold leading-none ${cls[status]}`}>{RACE_STATUS_LABEL[status]}</span>;
}

export function DemoBadge({ mode }: { mode: RaceMode }) {
  if (mode !== 'demo') return null;
  return (
    <span className="display inline-flex items-center bg-gold-500 px-2.5 py-1 text-[13px] font-bold leading-none text-black" title="Carrera de demostración: participantes y telemetría simulados">
      DEMO
    </span>
  );
}

export function DemoBanner() {
  return (
    <div role="note" className="border-b border-gold-500 bg-gold-500 px-4 py-1.5 text-center text-sm font-medium text-black">
      <strong className="display font-bold">Modo demo</strong> · Participantes ficticios y telemetría simulada. Ningún dato de esta carrera es real ni oficial.
    </div>
  );
}

/** Celda de la franja de datos: rótulo pequeño en mayúsculas y cifra grande condensada. */
export function Stat({ label, value, sub }: { label: string; value: ReactNode; sub?: ReactNode; icon?: ReactNode }) {
  return (
    <div className="min-w-0 border-b border-r border-neutral-200 px-5 py-3 dark:border-tv-700">
      <div className="display truncate text-[13px] font-semibold text-neutral-500 dark:text-tv-300">{label}</div>
      <div className="tnum truncate font-[family-name:var(--font-display)] text-3xl font-bold leading-tight sm:text-4xl">{value}</div>
      {sub && <div className="muted truncate text-xs">{sub}</div>}
    </div>
  );
}

export function Spinner({ label = 'Cargando…' }: { label?: string }) {
  return (
    <div className="flex items-center justify-center gap-3 p-8 text-sm muted" role="status">
      <span className="size-5 animate-spin rounded-full border-2 border-gold-500 border-t-transparent" />
      {label}
    </div>
  );
}

export function ErrorBox({ children }: { children: ReactNode }) {
  return (
    <div role="alert" className=" border border-red-500/40 bg-red-500/10 px-4 py-3 text-sm text-red-800 dark:text-red-200">
      {children}
    </div>
  );
}

/** Diálogo modal accesible (usa <dialog> nativo). */
export function Modal({ open, onClose, title, children, wide }: { open: boolean; onClose: () => void; title: string; children: ReactNode; wide?: boolean }) {
  const ref = useRef<HTMLDialogElement>(null);
  useEffect(() => {
    const d = ref.current;
    if (!d) return;
    if (open && !d.open) d.showModal();
    if (!open && d.open) d.close();
  }, [open]);
  return (
    <dialog
      ref={ref}
      onClose={onClose}
      className={`m-auto w-[calc(100%-2rem)] ${wide ? 'max-w-3xl' : 'max-w-lg'} border border-neutral-200 bg-white p-0 text-slate-900 shadow-2xl backdrop:bg-black/60 dark:border-tv-700 dark:bg-tv-850 dark:text-slate-100`}
    >
      {open && (
        <div className="p-5">
          <div className="mb-4 flex items-start justify-between gap-4">
            <h2 className="text-lg font-semibold">{title}</h2>
            <button className="btn-ghost -mr-2 -mt-1 px-2 py-1" onClick={onClose} aria-label="Cerrar">
              ✕
            </button>
          </div>
          {children}
        </div>
      )}
    </dialog>
  );
}

/** Confirmación obligatoria antes de acciones destructivas. */
export function ConfirmDialog({
  open,
  title,
  message,
  confirmLabel = 'Confirmar',
  danger = true,
  requireText,
  onConfirm,
  onCancel,
}: {
  open: boolean;
  title: string;
  message: ReactNode;
  confirmLabel?: string;
  danger?: boolean;
  /** Si se indica, el usuario debe escribir este texto para habilitar el botón. */
  requireText?: string;
  onConfirm: () => void;
  onCancel: () => void;
}) {
  const inputRef = useRef<HTMLInputElement>(null);
  return (
    <Modal open={open} onClose={onCancel} title={title}>
      <div className="space-y-4 text-sm">
        <div>{message}</div>
        {requireText && (
          <div>
            <label className="label" htmlFor="confirm-text">
              Escribe «{requireText}» para confirmar
            </label>
            <input id="confirm-text" ref={inputRef} className="input" autoComplete="off" onChange={(e) => (e.target.dataset.ok = String(e.target.value === requireText))} />
          </div>
        )}
        <div className="flex justify-end gap-2">
          <button className="btn-secondary" onClick={onCancel}>
            Cancelar
          </button>
          <button
            className={danger ? 'btn-danger' : 'btn-primary'}
            onClick={() => {
              if (requireText && inputRef.current?.value !== requireText) {
                inputRef.current?.focus();
                return;
              }
              onConfirm();
            }}
          >
            {confirmLabel}
          </button>
        </div>
      </div>
    </Modal>
  );
}
