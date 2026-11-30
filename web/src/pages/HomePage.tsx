import { useEffect, useState } from 'react';
import { Link } from 'react-router';
import { PublicLayout } from '../components/Layout';
import { DemoBadge, ErrorBox, RaceStatusBadge, Spinner } from '../components/ui';
import { api } from '../lib/api';
import { formatDate, formatKm } from '../lib/format';
import type { RaceSummary } from '../lib/types';

function RaceCard({ r }: { r: RaceSummary }) {
  return (
    <Link
      to={`/carreras/${r.slug}`}
      className="panel group flex flex-col gap-3 p-5 transition-colors hover:border-gold-500 focus-visible:outline-2 focus-visible:outline-gold-500"
    >
      <div className="flex items-center gap-2">
        <RaceStatusBadge status={r.status} />
        <DemoBadge mode={r.mode} />
      </div>
      <h3 className="display text-2xl font-bold leading-tight">{r.name}</h3>
      <dl className="grid grid-cols-[auto_1fr] gap-x-4 gap-y-1 text-[15px]">
        <dt className="display text-[13px] text-neutral-500 dark:text-tv-300">Fecha</dt>
        <dd>{formatDate(r.startedAt ?? r.scheduledStart, r.timezone)}</dd>
        {r.location && (
          <>
            <dt className="display text-[13px] text-neutral-500 dark:text-tv-300">Lugar</dt>
            <dd className="truncate">{r.location}</dd>
          </>
        )}
        <dt className="display text-[13px] text-neutral-500 dark:text-tv-300">Recorrido</dt>
        <dd>
          {r.routeLengthM ? formatKm(r.routeLengthM * r.laps) : 'Por definir'}
          {r.laps > 1 && ` · ${r.laps} vueltas`} · {r.participantCount ?? 0} ciclistas
        </dd>
      </dl>
      <span className="display mt-auto text-[15px] font-bold text-gold-700 group-hover:underline dark:text-gold-400">
        {r.status === 'live' ? 'Seguir en directo' : r.status === 'finished' ? 'Ver resultados' : 'Ver carrera'} →
      </span>
    </Link>
  );
}

function Section({ title, races, empty }: { title: string; races: RaceSummary[]; empty: string }) {
  return (
    <section className="space-y-4">
      <h2 className="display flex items-center gap-3 text-2xl font-extrabold">
        <span className="h-6 w-1.5 bg-gold-500" aria-hidden />
        {title}
      </h2>
      {races.length ? (
        <div className="grid gap-4 sm:grid-cols-2 lg:grid-cols-3">{races.map((r) => <RaceCard key={r.id} r={r} />)}</div>
      ) : (
        <p className="muted text-[15px]">{empty}</p>
      )}
    </section>
  );
}

export function HomePage() {
  const [races, setRaces] = useState<RaceSummary[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  useEffect(() => {
    const load = () =>
      api<{ races: RaceSummary[] }>('/api/v1/races')
        .then((r) => setRaces(r.races))
        .catch((e) => setError(e.message));
    load();
    const t = setInterval(load, 30_000);
    return () => clearInterval(t);
  }, []);

  return (
    <PublicLayout>
      <div className="border-b border-neutral-200 dark:border-tv-700">
        <div className="mx-auto max-w-6xl px-4 py-10">
          <h1 className="display text-5xl font-extrabold leading-none sm:text-6xl">Carreras</h1>
          <p className="mt-3 max-w-2xl text-[17px] text-neutral-600 dark:text-tv-300">Posiciones, tiempos y diferencias de cada ciclista, al momento.</p>
        </div>
      </div>
      <div className="mx-auto max-w-6xl space-y-12 px-4 py-10">
        {error && <ErrorBox>No se pudieron cargar las carreras: {error}</ErrorBox>}
        {!races && !error && <Spinner />}
        {races && (
          <>
            <Section title="En directo" races={races.filter((r) => r.status === 'live')} empty="No hay carreras en directo ahora mismo." />
            <Section title="Próximas competiciones" races={races.filter((r) => r.status === 'scheduled')} empty="No hay carreras programadas." />
            <Section title="Finalizadas" races={races.filter((r) => r.status === 'finished')} empty="Todavía no hay carreras finalizadas." />
          </>
        )}
      </div>
    </PublicLayout>
  );
}
