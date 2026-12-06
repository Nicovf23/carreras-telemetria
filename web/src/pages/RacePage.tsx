import { useEffect, useMemo, useState } from 'react';
import { Link, useParams, useSearchParams } from 'react-router';
import { IconBattery, IconHeart, IconSearch, IconSignal } from '../components/icons';
import { PublicLayout } from '../components/Layout';
import { RaceMap } from '../components/RaceMap';
import { elapsedFor, StandingsTable } from '../components/StandingsTable';
import { DemoBadge, DemoBanner, ErrorBox, Flag, FreshnessBadge, RaceStatusBadge, Spinner, Stat } from '../components/ui';
import { useLiveRace, useRaceClock, type ConnState } from '../hooks/useLiveRace';
import { api, ApiError, errorMessage, post } from '../lib/api';
import { countryName, describeGap, formatAge, formatClock, formatDate, formatDuration, formatKm, formatMeters, riderColor, STATUS_LABEL } from '../lib/format';
import type { LiveRow, LiveSnapshot, RaceDetail } from '../lib/types';

/** Reinicia la simulación DEMO (borra los datos simulados y da una nueva salida). */
function RestartDemoButton({ slug }: { slug: string }) {
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState<string | null>(null);
  const restart = async () => {
    setBusy(true);
    setErr(null);
    try {
      await post(`/api/v1/races/${encodeURIComponent(slug)}/demo/restart`);
    } catch (e) {
      setErr(errorMessage(e));
    } finally {
      setBusy(false);
    }
  };
  return (
    <div className="flex flex-col items-end">
      <button className="btn-secondary py-1.5" onClick={restart} disabled={busy} title="Borra los datos simulados y vuelve a dar la salida">
        {busy ? 'Reiniciando…' : 'Reiniciar DEMO'}
      </button>
      {err && <span className="mt-1 text-[11px] text-red-600 dark:text-red-400">{err}</span>}
    </div>
  );
}

function ConnIndicator({ conn, running }: { conn: ConnState; running: boolean }) {
  const map: Record<ConnState, [string, string]> = {
    connected: [running ? 'Señal en vivo' : 'Conectado', 'bg-neutral-900 text-white dark:bg-white dark:text-black'],
    connecting: ['Conectando…', 'bg-neutral-200 text-neutral-800 dark:bg-tv-700 dark:text-neutral-100'],
    reconnecting: ['Reconectando…', 'bg-gold-500 text-black'],
    offline: ['Sin conexión · cada 5 s', 'bg-onair text-white'],
  };
  const [label, cls] = map[conn];
  return (
    <span className={`display inline-flex items-center gap-2 px-2.5 py-1 text-[13px] font-bold leading-none ${cls}`} role="status" aria-live="polite">
      <span className={`size-2 ${conn === 'connected' ? 'bg-live' : conn === 'offline' ? 'bg-lost' : 'bg-delayed'} ${conn === 'connected' && running ? 'pulse-dot' : ''}`} />
      {label}
    </span>
  );
}

function SelectedRider({ r, now, slug, snapshot }: { r: LiveRow; now: number | null; slug: string; snapshot: LiveSnapshot }) {
  const gl = describeGap(r.gapLeader);
  const gp = describeGap(r.gapPrev);
  const age = r.lastFixAt && now !== null ? now - Date.parse(r.lastFixAt) : null;
  const total = snapshot.race.courseLengthM;
  return (
    <div className="panel p-4">
      <div className="flex items-start gap-3">
        <span className="flex size-12 shrink-0 items-center justify-center font-[family-name:var(--font-display)] text-2xl font-bold text-white" style={{ background: riderColor(r.bib) }}>
          {r.bib}
        </span>
        <div className="min-w-0 flex-1">
          <div className="flex items-center gap-2">
            <h2 className="display truncate text-2xl font-bold">
              {r.firstName} {r.lastName}
            </h2>
            <Flag code={r.countryCode} className="text-lg" />
          </div>
          <div className="muted truncate text-sm">
            {r.team} · {countryName(r.countryCode)}
          </div>
        </div>
        <div className="text-right">
          <div className="tnum font-[family-name:var(--font-display)] text-4xl font-bold leading-none">{r.position ?? '—'}</div>
          <div className="display muted text-[12px]">{r.position ? 'posición' : STATUS_LABEL[r.status]}</div>
        </div>
      </div>

      <div className="mt-4 grid grid-cols-3 border-y border-neutral-200 py-2 text-center dark:border-tv-700">
        <div>
          <div className="tnum font-[family-name:var(--font-display)] text-3xl font-bold">{r.speedKmh !== null ? r.speedKmh.toFixed(1) : '—'}</div>
          <div className="muted text-[11px]">km/h{r.speedSource === 'estimated' ? ' (estim.)' : ''}</div>
        </div>
        <div>
          <div className="tnum font-[family-name:var(--font-display)] text-3xl font-bold text-rose-600 dark:text-rose-400">{r.hr ? r.hr.bpm : '—'}</div>
          <div className="muted flex items-center justify-center gap-1 text-[11px]">
            <IconHeart className="size-3" />
            {r.hr ? 'ppm' : { no_sensor: 'sin sensor', private: 'privada', no_data: 'sin datos', stale: 'sin señal', ok: '' }[r.hrState]}
          </div>
        </div>
        <div>
          <div className="tnum font-[family-name:var(--font-display)] text-3xl font-bold">{formatKm(r.progress)}</div>
          <div className="muted text-[11px]">{total ? `de ${formatKm(total)}` : 'recorridos'}</div>
        </div>
      </div>

      <dl className="mt-4 grid grid-cols-2 gap-x-4 gap-y-2 text-sm">
        <dt className="muted">Tiempo</dt>
        <dd className="tnum text-right font-semibold">{formatDuration(elapsedFor(r, now))}</dd>
        <dt className="muted">Dif. líder</dt>
        <dd className="tnum text-right" title={gl.title}>{gl.text}</dd>
        <dt className="muted">Dif. anterior</dt>
        <dd className="tnum text-right" title={gp.title}>{gp.text}</dd>
        <dt className="muted">Distancia al anterior</dt>
        <dd className="tnum text-right">
          {r.courseDistanceToPrevM !== null ? `${formatMeters(r.courseDistanceToPrevM)} por carretera` : r.distanceToPrevM !== null ? `${formatMeters(r.distanceToPrevM)} en línea recta` : '—'}
        </dd>
        <dt className="muted">Último punto</dt>
        <dd className="text-right">
          {r.lastCheckpoint ? (
            <>
              {r.lastCheckpoint.name} <span className="tnum muted">{formatDuration(r.lastCheckpoint.splitMs)}</span>
            </>
          ) : (
            '—'
          )}
        </dd>
        <dt className="muted">Última posición</dt>
        <dd className="text-right">{formatAge(age)}</dd>
      </dl>

      <div className="mt-3 flex flex-wrap items-center gap-x-4 gap-y-1 border-t border-neutral-200 pt-3 text-xs dark:border-tv-700">
        {r.status === 'finished' ? <span className="muted">En meta</span> : <FreshnessBadge f={r.freshness} seenAt={r.device?.lastSeenAt} />}
        {r.device?.battery !== null && r.device?.battery !== undefined && (
          <span className="muted flex items-center gap-1">
            <IconBattery className="size-3.5" /> {Math.round(r.device.battery)}%
          </span>
        )}
        {r.device?.rssi !== null && r.device?.rssi !== undefined && (
          <span className="muted flex items-center gap-1">
            <IconSignal className="size-3.5" /> {r.device.network} {r.device.rssi} dBm
          </span>
        )}
        {!r.device && <span className="muted">Sin dispositivo asignado</span>}
        <Link to={`/carreras/${slug}/participantes/${r.bib}`} className="ml-auto font-semibold text-gold-700 hover:underline dark:text-gold-400">
          Perfil completo →
        </Link>
      </div>
    </div>
  );
}

export function RacePage() {
  const { slug } = useParams();
  const [detail, setDetail] = useState<RaceDetail | null>(null);
  const [detailErr, setDetailErr] = useState<string | null>(null);
  const { snapshot, receivedAt, conn, error } = useLiveRace(slug);
  const now = useRaceClock(snapshot, receivedAt);
  const [params, setParams] = useSearchParams();
  const selectedId = params.get('sel');
  const [q, setQ] = useState('');
  const [cat, setCat] = useState('');
  const [team, setTeam] = useState('');
  const [country, setCountry] = useState('');

  useEffect(() => {
    if (!slug) return;
    let alive = true;
    let retry: ReturnType<typeof setTimeout>;
    const load = () =>
      api<RaceDetail>(`/api/v1/races/${encodeURIComponent(slug)}`)
        .then((d) => {
          if (!alive) return;
          setDetail(d);
          setDetailErr(null);
        })
        .catch((e) => {
          if (!alive) return;
          // 404 es definitivo; cualquier otro error (servidor reiniciando, red) se reintenta.
          if (e instanceof ApiError && e.status === 404) setDetailErr(e.message);
          else retry = setTimeout(load, 3000);
        });
    load();
    return () => {
      alive = false;
      clearTimeout(retry);
    };
  }, [slug, snapshot?.race.status]);

  const select = (id: string) => {
    const p = new URLSearchParams(params);
    if (p.get('sel') === id) p.delete('sel');
    else p.set('sel', id);
    setParams(p, { replace: true });
  };

  const rows = snapshot?.rows ?? [];
  const teams = useMemo(() => [...new Set(rows.map((r) => r.team).filter(Boolean))].sort(), [rows]);
  const countries = useMemo(() => [...new Set(rows.map((r) => r.countryCode))].sort((a, b) => countryName(a).localeCompare(countryName(b), 'es')), [rows]);
  const filtered = useMemo(() => {
    const s = q.trim().toLowerCase();
    return rows.filter(
      (r) =>
        (!cat || r.categoryCode === cat) &&
        (!team || r.team === team) &&
        (!country || r.countryCode === country) &&
        (!s || String(r.bib) === s || `${r.firstName} ${r.lastName}`.toLowerCase().includes(s)),
    );
  }, [rows, q, cat, team, country]);
  const selected = rows.find((r) => r.participantId === selectedId) ?? null;

  if (detailErr) {
    return (
      <PublicLayout>
        <div className="mx-auto max-w-3xl p-6">
          <ErrorBox>{detailErr ?? error}</ErrorBox>
          <Link to="/" className="btn-secondary mt-4">
            ← Volver a las carreras
          </Link>
        </div>
      </PublicLayout>
    );
  }
  if (!detail || !snapshot) {
    return (
      <PublicLayout>
        <Spinner label="Cargando carrera…" />
      </PublicLayout>
    );
  }

  const race = detail.race;
  const leader = snapshot.rows.find((r) => r.position === 1);
  const raceElapsed = snapshot.race.startedAt && now !== null ? now - Date.parse(snapshot.race.startedAt) : null;
  const leaderElapsed = leader ? elapsedFor(leader, now) : null;
  const avgKmh = leader?.progress && leaderElapsed ? leader.progress / 1000 / (leaderElapsed / 3_600_000) : null;
  const racing = snapshot.rows.filter((r) => r.status === 'racing').length;
  const total = snapshot.race.courseLengthM;
  const pct = total && leader?.progress ? Math.min(100, (leader.progress / total) * 100) : 0;

  return (
    <PublicLayout banner={race.mode === 'demo' ? <DemoBanner /> : undefined}>
      <div className="mx-auto max-w-[1600px] space-y-4 px-3 py-4 sm:px-4">
        {/* Cabecera */}
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div className="min-w-0">
            <div className="flex flex-wrap items-center gap-2">
              <h1 className="display text-3xl font-extrabold sm:text-4xl">{race.name}</h1>
              <RaceStatusBadge status={snapshot.race.status} />
              <DemoBadge mode={race.mode} />
            </div>
            <p className="muted mt-0.5 text-sm">
              {formatDate(race.startedAt ?? race.scheduledStart, race.timezone)} · {race.location}
              {detail.categories.length > 0 && ` · ${detail.categories.map((c) => c.name).join(', ')}`}
            </p>
          </div>
          <div className="flex items-center gap-3">
            {race.mode === 'demo' && <RestartDemoButton slug={race.slug} />}
            <ConnIndicator conn={conn} running={snapshot.clock.running} />
            <div className="text-right">
              <div className="tnum font-[family-name:var(--font-display)] text-3xl font-bold leading-none">{now !== null ? formatClock(now, race.timezone) : '—'}</div>
              <div className="display muted mt-0.5 text-[12px]">
                Hora de carrera{race.mode === 'demo' && snapshot.clock.rate !== 1 ? ` · simulación ×${snapshot.clock.rate}` : ''}
              </div>
            </div>
          </div>
        </div>

        {/* Franja de datos, como el rótulo de una retransmisión */}
        <div className="border-l border-t border-neutral-200 dark:border-tv-700">
          <div className="grid grid-cols-2 md:grid-cols-3 xl:grid-cols-5">
            <Stat value={formatDuration(snapshot.race.status === 'live' ? raceElapsed : leaderElapsed)} label="Tiempo de carrera" />
            <Stat value={formatKm(leader?.progress ?? null)} label="Distancia del líder" />
            <Stat value={avgKmh ? `${avgKmh.toFixed(1)} km/h` : '—'} label="Media del líder" />
            <Stat value={`${racing} / ${snapshot.rows.length}`} label="En carrera" />
            <Stat
              value={`${Math.round(pct)}%`}
              label="Progreso"
              sub={`${formatKm(leader?.progress ?? 0)} de ${formatKm(total)}${race.laps > 1 ? ` · ${race.laps} vueltas` : ''}`}
            />
          </div>
          <div className="h-1.5 border-r border-neutral-200 bg-neutral-200 dark:border-tv-700 dark:bg-tv-800" role="progressbar" aria-label="Progreso del líder" aria-valuenow={Math.round(pct)} aria-valuemin={0} aria-valuemax={100}>
            <div className="h-full bg-gold-500 transition-all" style={{ width: `${pct}%` }} />
          </div>
        </div>

        {/* Mapa + panel lateral */}
        <div className="grid gap-4 xl:grid-cols-12">
          <RaceMap
            className="map-frozen h-[55vh] min-h-[340px] xl:col-span-8 xl:h-[600px]"
            route={race.route}
            checkpoints={snapshot.checkpoints}
            rows={filtered}
            selectedId={selectedId}
            onSelect={select}
          />
          <div className="space-y-4 xl:col-span-4">
            {selected ? (
              <SelectedRider r={selected} now={now} slug={race.slug} snapshot={snapshot} />
            ) : (
              <div className="panel muted p-4 text-sm">Selecciona un ciclista en el mapa o en la clasificación para ver sus datos.</div>
            )}
            <div className="panel p-4">
              <h2 className="display mb-2 text-lg font-bold">Puntos de control</h2>
              <ol className="space-y-1.5 text-sm">
                {snapshot.checkpoints.map((c) => {
                  const passed = snapshot.rows.filter((r) => r.progress !== null && r.progress >= c.distanceM && c.kind !== 'start').length;
                  return (
                    <li key={c.id} className="flex items-center gap-2">
                      <span className={`size-2.5 ${c.kind === 'start' ? 'bg-green-500' : c.kind === 'finish' ? 'bg-red-500' : 'bg-amber-500'}`} />
                      <span className="flex-1 truncate">{c.name}</span>
                      <span className="muted tnum text-xs">km {(c.distanceM / 1000).toFixed(1)}</span>
                      {c.kind !== 'start' && <span className="muted tnum w-16 text-right text-xs">{passed} pasados</span>}
                    </li>
                  );
                })}
                {snapshot.checkpoints.length === 0 && <li className="muted">Esta carrera no tiene puntos de control: las diferencias pueden no estar disponibles.</li>}
              </ol>
            </div>
            <div className="panel muted space-y-1 p-4 text-xs">
              <p>
                <strong className="text-neutral-800 dark:text-neutral-100">Diferencias:</strong> medidas en el último punto de control común. «≈» indica una diferencia estimada (cuándo pasó
                el corredor de referencia por la posición actual). «Sin ref.» significa que no hay datos fiables para calcularla.
              </p>
              <p>Velocidad con * = estimada a partir de las dos últimas posiciones.</p>
            </div>
          </div>
        </div>

        {/* Clasificación */}
        <section className="panel overflow-hidden" aria-labelledby="clasif">
          <div className="flex flex-wrap items-end gap-3 border-b border-neutral-200 p-3 dark:border-tv-700">
            <h2 id="clasif" className="display mr-auto text-2xl font-extrabold">
              Clasificación en vivo
            </h2>
            <div className="relative">
              <IconSearch className="muted pointer-events-none absolute left-2.5 top-1/2 size-4 -translate-y-1/2" />
              <input className="input w-48 pl-8" placeholder="Dorsal o nombre" value={q} onChange={(e) => setQ(e.target.value)} aria-label="Buscar por dorsal o nombre" />
            </div>
            {detail.categories.length > 0 && (
              <select className="input w-auto" value={cat} onChange={(e) => setCat(e.target.value)} aria-label="Categoría">
                <option value="">Todas las categorías</option>
                {detail.categories.map((c) => (
                  <option key={c.code} value={c.code}>
                    {c.name}
                  </option>
                ))}
              </select>
            )}
            <select className="input w-auto" value={team} onChange={(e) => setTeam(e.target.value)} aria-label="Equipo">
              <option value="">Todos los equipos</option>
              {teams.map((t) => (
                <option key={t}>{t}</option>
              ))}
            </select>
            <select className="input w-auto" value={country} onChange={(e) => setCountry(e.target.value)} aria-label="País">
              <option value="">Todos los países</option>
              {countries.map((c) => (
                <option key={c} value={c}>
                  {countryName(c)}
                </option>
              ))}
            </select>
            {(q || cat || team || country) && (
              <button
                className="btn-ghost"
                onClick={() => {
                  setQ('');
                  setCat('');
                  setTeam('');
                  setCountry('');
                }}
              >
                Limpiar
              </button>
            )}
          </div>
          <StandingsTable rows={filtered} now={now} selectedId={selectedId} onSelect={select} raceSlug={race.slug} />
          <div className="muted border-t border-neutral-200 px-3 py-2 text-[11px] dark:border-tv-700">
            Actualizado {formatClock(snapshot.generatedAt)} (hora local) · {filtered.length} de {rows.length} participantes
          </div>
        </section>
      </div>
    </PublicLayout>
  );
}
