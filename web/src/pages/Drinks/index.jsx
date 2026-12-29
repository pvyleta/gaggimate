import Sortable from 'sortablejs';
import { useCallback, useEffect, useMemo, useRef, useState } from 'preact/hooks';
import { useComputed, useSignalEffect } from '@preact/signals';
import { FontAwesomeIcon } from '@fortawesome/react-fontawesome';
import { faGripVertical } from '@fortawesome/free-solid-svg-icons/faGripVertical';
import { faPlus } from '@fortawesome/free-solid-svg-icons/faPlus';
import { Trans, useLingui } from '@lingui/react/macro';
import Card from '../../components/Card.jsx';
import { Spinner } from '../../components/Spinner.jsx';
import { machine } from '../../services/ApiService.js';
import { useApiService, useProfileList } from '../../services/hooks.js';
import {
  ICONS,
  ICON_NAMES,
  MAX_DRINKS,
  MAX_NAME_LENGTH,
  MAX_STEAM_TIMEOUT_MIN,
  MAX_WEIGHT_G,
  MIN_STEAM_TIMEOUT_MIN,
  MIN_WEIGHT_G,
  STEAM_ICON,
  drinkError,
  drinkWeight,
  iconFor,
  moveDrink,
  newDrink,
  toSaveRequest,
  withSteam,
} from './drinks.js';

// The home screen shows four drinks a page.
const PAGE_SIZE = 4;

// An icon as a mask over the text colour, so it follows the theme like the rest of the text.
const mask = (body, size, strokeWidth) => {
  const svg =
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${size} ${size}" fill="none" stroke="#000" ` +
    `stroke-width="${strokeWidth}" stroke-linecap="round" stroke-linejoin="round">${body}</svg>`;
  return `url("data:image/svg+xml,${encodeURIComponent(svg)}")`;
};
const iconMasks = Object.fromEntries(
  Object.entries(ICONS).map(([name, body]) => [name, mask(body, 48, 3)]),
);
const steamMask = mask(STEAM_ICON, 24, 2.5);

function MaskIcon({ image, className }) {
  return (
    <span
      className={`inline-block bg-current ${className}`}
      style={{ maskImage: image, WebkitMaskImage: image, maskSize: '100%', WebkitMaskSize: '100%' }}
      aria-hidden='true'
    />
  );
}

export function DrinkIcon({ name, className = 'h-6 w-6' }) {
  return <MaskIcon image={iconMasks[name]} className={className} />;
}

// The machine's mark of a drink that steams afterwards: the steam cut out of a filled circle.
function SteamBadge({ className }) {
  return (
    <span
      className={`flex aspect-square items-center justify-center rounded-full ${className}`}
      data-testid='steam-badge'
    >
      <MaskIcon image={steamMask} className='h-[65%] w-[65%]' />
    </span>
  );
}

function subtitle(drink, profile) {
  const weight = drinkWeight(drink, profile);
  const parts = [];
  if (weight > 0) parts.push(`${Math.round(weight)} g`);
  if (profile) parts.push(profile.label);
  return parts.join(' · ');
}

// The machine's home screen once warm: cream buttons on black, four a page, the first one the default.
function Preview({ drinks, profilesById, focusIndex }) {
  const page = Math.max(0, Math.floor(focusIndex / PAGE_SIZE));
  const shown = drinks.slice(page * PAGE_SIZE, page * PAGE_SIZE + PAGE_SIZE);
  return (
    <div
      className='relative w-full max-w-2xl overflow-hidden rounded-lg bg-black text-[#f3ead8]'
      style={{ aspectRatio: '536 / 240' }}
      data-testid='drinks-preview'
    >
      <div className='absolute inset-x-0 top-[18%] grid grid-cols-4'>
        {shown.map((d, i) => {
          const profile = profilesById.get(d.profile);
          const index = page * PAGE_SIZE + i;
          return (
            <div key={d.id} className='flex min-w-0 flex-col items-center px-1'>
              <div
                className={`relative flex aspect-square w-[84%] items-center justify-center rounded-full border-2 border-[#f3ead8] ${index === focusIndex ? 'bg-[#f3ead8] text-black' : ''}`}
              >
                <DrinkIcon name={iconFor(d, profile)} className='h-[56%] w-[56%]' />
                {d.after === 'steam' && (
                  <SteamBadge className='absolute -top-[8%] left-[70%] w-[40%] border-2 border-black bg-[#f3ead8] text-black' />
                )}
              </div>
              <div className='mt-[6%] line-clamp-2 w-full text-center text-[clamp(8px,2.6vw,15px)] leading-tight font-semibold break-words'>
                {d.name}
              </div>
            </div>
          );
        })}
      </div>
    </div>
  );
}

function DrinkList({ drinks, profilesById, editingId, onEdit, onMove, onAdd, canAdd }) {
  const listRef = useRef(null);
  const onMoveRef = useRef(onMove);
  onMoveRef.current = onMove;

  useEffect(() => {
    if (!listRef.current) return undefined;
    const sortable = Sortable.create(listRef.current, {
      animation: 150,
      handle: '.drag-handle',
      onEnd: ({ item, from, oldIndex, newIndex }) => {
        // Put the row back where Preact rendered it, and let the new order render it again.
        from.insertBefore(item, from.children[oldIndex + (oldIndex > newIndex ? 1 : 0)] ?? null);
        onMoveRef.current(oldIndex, newIndex);
      },
    });
    return () => sortable.destroy();
  }, []);

  return (
    <div className='flex flex-col gap-2'>
      <ul ref={listRef} className='flex flex-col gap-1' data-testid='drinks-list'>
        {drinks.map((d, i) => {
          const profile = profilesById.get(d.profile);
          return (
            <li
              key={d.id}
              className={`flex items-center gap-2 rounded-lg px-2 py-2 ${d.id === editingId ? 'bg-base-200' : ''}`}
            >
              <span className='drag-handle text-base-content/40 cursor-grab px-1'>
                <FontAwesomeIcon icon={faGripVertical} />
              </span>
              <button
                type='button'
                className='flex min-w-0 flex-1 items-center gap-3 text-left'
                onClick={() => onEdit(d.id)}
              >
                <DrinkIcon name={iconFor(d, profile)} className='h-7 w-7 shrink-0' />
                <span className='min-w-0 flex-1'>
                  <span className='flex items-center gap-1 font-semibold'>
                    <span className='truncate'>{d.name}</span>
                    {d.after === 'steam' && (
                      <SteamBadge className='bg-base-content text-base-100 w-6 shrink-0' />
                    )}
                  </span>
                  <span className='text-base-content/60 block truncate text-sm'>
                    {subtitle(d, profile)}
                  </span>
                </span>
                {i === 0 && (
                  <span className='badge badge-sm badge-ghost'>
                    <Trans>Default</Trans>
                  </span>
                )}
              </button>
            </li>
          );
        })}
      </ul>
      <button
        type='button'
        className='btn btn-outline btn-sm border-dashed'
        onClick={onAdd}
        disabled={!canAdd}
      >
        <FontAwesomeIcon icon={faPlus} />
        <Trans>New drink</Trans>
      </button>
      <p className='text-base-content/60 text-xs'>
        <Trans>
          Drag to order. The first drink is the default: the machine heats for it, and the brew
          switch starts it.
        </Trans>
      </p>
    </div>
  );
}

function DrinkForm({ drink, profiles, profile, grindAvailable, onChange, onDelete, error }) {
  const { t } = useLingui();
  const set = field => e => onChange({ ...drink, [field]: e.currentTarget.value });
  const profileEnd = drinkWeight({ weight: 0 }, profile);
  const errors = {
    name: t`Give the drink a name.`,
    nameLength: t`Use at most ${MAX_NAME_LENGTH} characters.`,
    profile: t`Pick a profile.`,
    weight: t`Use ${MIN_WEIGHT_G} to ${MAX_WEIGHT_G} g, or leave it empty for the profile's own end.`,
    steamTimeout: t`Use ${MIN_STEAM_TIMEOUT_MIN} to ${MAX_STEAM_TIMEOUT_MIN} minutes.`,
  };

  return (
    <div className='flex flex-col gap-4'>
      <label className='form-control'>
        <span className='label-text mb-1 text-sm font-medium'>
          <Trans>Name</Trans>
        </span>
        <input
          className='input input-bordered w-full'
          value={drink.name}
          maxLength={MAX_NAME_LENGTH}
          onInput={set('name')}
          data-testid='drink-name'
        />
      </label>

      <div>
        <span className='mb-1 block text-sm font-medium'>
          <Trans>Icon</Trans>
        </span>
        <div className='flex flex-wrap gap-2'>
          {['auto', ...ICON_NAMES].map(name => {
            const active = (drink.icon || 'auto') === name;
            return (
              <button
                key={name}
                type='button'
                title={name}
                aria-pressed={active}
                className={`btn btn-square h-12 w-12 ${active ? 'btn-primary' : 'btn-ghost bg-base-200'}`}
                onClick={() => onChange({ ...drink, icon: name })}
              >
                {name === 'auto' ? (
                  <span className='text-xs font-semibold'>
                    <Trans>Auto</Trans>
                  </span>
                ) : (
                  <DrinkIcon name={name} className='h-8 w-8' />
                )}
              </button>
            );
          })}
        </div>
        <p className='text-base-content/60 mt-1 text-xs'>
          <Trans>Auto picks by weight and steam.</Trans>
        </p>
      </div>

      <div className='flex flex-wrap gap-4'>
        <label className='form-control min-w-48 flex-1'>
          <span className='label-text mb-1 text-sm font-medium'>
            <Trans>Profile</Trans>
          </span>
          <select
            className='select select-bordered w-full'
            value={drink.profile}
            onChange={set('profile')}
            data-testid='drink-profile'
          >
            {!profile && <option value={drink.profile}>{t`Pick a profile`}</option>}
            {profiles.map(p => (
              <option key={p.id} value={p.id}>
                {p.label}
              </option>
            ))}
          </select>
        </label>
        <label className='form-control w-32'>
          <span className='label-text mb-1 text-sm font-medium'>
            <Trans>Target (g)</Trans>
          </span>
          <input
            className='input input-bordered w-full'
            type='number'
            inputMode='decimal'
            min={MIN_WEIGHT_G}
            max={MAX_WEIGHT_G}
            step='0.5'
            value={drink.weight > 0 ? drink.weight : ''}
            placeholder={profileEnd > 0 ? String(Math.round(profileEnd)) : t`Profile`}
            onInput={e => onChange({ ...drink, weight: Number(e.currentTarget.value) || 0 })}
            data-testid='drink-weight'
          />
        </label>
      </div>

      <label className='label cursor-pointer justify-start gap-3'>
        <input
          type='checkbox'
          className='toggle toggle-primary'
          checked={drink.after === 'steam'}
          onChange={e => onChange(withSteam(drink, e.currentTarget.checked))}
          data-testid='drink-steam'
        />
        <span className='label-text text-sm'>
          <Trans>Steam after the shot</Trans>
        </span>
      </label>

      {drink.after === 'steam' && (
        <label className='form-control w-56'>
          <span className='label-text mb-1 text-sm font-medium'>
            <Trans>Back to brew temperature after (min)</Trans>
          </span>
          <input
            className='input input-bordered w-full'
            type='number'
            min={MIN_STEAM_TIMEOUT_MIN}
            max={MAX_STEAM_TIMEOUT_MIN}
            step='1'
            value={drink.steamTimeout}
            onInput={e => onChange({ ...drink, steamTimeout: Number(e.currentTarget.value) })}
          />
        </label>
      )}

      {grindAvailable && (
        <label className='label cursor-pointer justify-start gap-3'>
          <input
            type='checkbox'
            className='toggle toggle-primary'
            checked={!!drink.grind}
            onChange={e => onChange({ ...drink, grind: e.currentTarget.checked })}
            data-testid='drink-grind'
          />
          <span className='label-text text-sm'>
            <Trans>Grind first: the first press grinds, the next brews</Trans>
          </span>
        </label>
      )}

      {error && <p className='text-error text-sm'>{errors[error]}</p>}

      <div>
        <button type='button' className='btn btn-outline btn-error btn-sm' onClick={onDelete}>
          <Trans>Delete drink</Trans>
        </button>
      </div>
    </div>
  );
}

export function Drinks() {
  const { t } = useLingui();
  const apiService = useApiService();
  const { profiles, loading: profilesLoading } = useProfileList();
  const [drinks, setDrinks] = useState(null);
  const [saved, setSaved] = useState(null);
  const [editingId, setEditingId] = useState(null);
  const [grindAvailable, setGrindAvailable] = useState(false);
  const [status, setStatus] = useState({ busy: false, message: '', error: false });

  const usable = useMemo(() => profiles.filter(p => !p.utility), [profiles]);
  const profilesById = useMemo(() => new Map(profiles.map(p => [p.id, p])), [profiles]);
  const profileIds = useMemo(() => new Set(profiles.map(p => p.id)), [profiles]);

  const revRef = useRef(undefined);
  const apply = useCallback(response => {
    const list = response?.drinks ?? [];
    revRef.current = response?.rev;
    setDrinks(list);
    if (response && 'grindAvailable' in response) setGrindAvailable(!!response.grindAvailable);
    setSaved(JSON.stringify(list));
    setEditingId(current => (list.some(d => d.id === current) ? current : (list[0]?.id ?? null)));
  }, []);

  const load = useCallback(async () => {
    try {
      const response = await apiService.request({ tp: 'req:drinks:list' });
      if (response?.error) throw new Error(response.error);
      apply(response);
    } catch (e) {
      setStatus({ busy: false, message: e.message, error: true });
    }
  }, [apiService, apply]);

  // Status messages replace machine.value many times a second: load once per connection, not once per message.
  const connected = useComputed(() => machine.value.connected);
  // A reconnect after a Wi-Fi drop keeps edits not saved yet; the save then sends them.
  const dirtyRef = useRef(false);
  useSignalEffect(() => {
    if (connected.value && !dirtyRef.current) load();
  });

  const editing = drinks?.find(d => d.id === editingId);
  const editingIndex = drinks?.findIndex(d => d.id === editingId) ?? 0;
  const firstError = useMemo(() => {
    if (!drinks || profilesLoading) return null;
    for (const d of drinks) {
      const error = drinkError(d, profileIds);
      if (error) return { id: d.id, error };
    }
    return null;
  }, [drinks, profileIds, profilesLoading]);
  const blockingName = drinks?.find(d => d.id === firstError?.id)?.name.trim() || t`a drink`;
  const dirty = drinks !== null && JSON.stringify(drinks) !== saved;
  dirtyRef.current = dirty;

  const update = changed => setDrinks(list => list.map(d => (d.id === changed.id ? changed : d)));
  const add = () => {
    const drink = newDrink(drinks, usable[0]?.id);
    setDrinks(list => [...list, drink]);
    setEditingId(drink.id);
  };
  const remove = id => {
    const rest = drinks.filter(d => d.id !== id);
    setDrinks(rest);
    setEditingId(current => (current === id ? (rest[0]?.id ?? null) : current));
  };

  const save = async () => {
    setStatus({ busy: true, message: '', error: false });
    try {
      const response = await apiService.request(toSaveRequest(drinks, revRef.current));
      if (response?.error) throw new Error(response.error);
      apply(response);
      setStatus({ busy: false, message: t`Saved.`, error: false });
    } catch (e) {
      setStatus({ busy: false, message: e.message, error: true });
    }
  };

  if (drinks === null) {
    return (
      <div className='flex w-full flex-row items-center justify-center py-16'>
        {status.error ? <p className='text-error'>{status.message}</p> : <Spinner size={8} />}
      </div>
    );
  }

  return (
    <>
      <div className='mb-4 flex flex-row items-center gap-2'>
        <h1 className='flex-grow text-2xl font-bold sm:text-3xl'>
          <Trans>Drinks</Trans>
        </h1>
        {status.message && (
          <span className={`text-sm ${status.error ? 'text-error' : 'text-success'}`}>
            {status.message}
          </span>
        )}
        <button
          type='button'
          className='btn btn-primary'
          onClick={save}
          disabled={!dirty || status.busy || !!firstError}
          data-testid='drinks-save'
        >
          <Trans>Save</Trans>
        </button>
      </div>

      <div className='grid grid-cols-1 gap-4 lg:grid-cols-12'>
        <Card sm={12} lg={4} title={t`Drinks`}>
          <DrinkList
            drinks={drinks}
            profilesById={profilesById}
            editingId={editingId}
            onEdit={setEditingId}
            onMove={(from, to) => setDrinks(list => moveDrink(list, from, to))}
            onAdd={add}
            canAdd={drinks.length < MAX_DRINKS && usable.length > 0}
          />
        </Card>
        <Card sm={12} lg={8} title={editing?.name || t`Drink`}>
          {editing ? (
            <DrinkForm
              drink={editing}
              profiles={usable}
              profile={profilesById.get(editing.profile)}
              grindAvailable={grindAvailable}
              onChange={update}
              onDelete={() => remove(editing.id)}
              error={firstError?.id === editing.id ? firstError.error : ''}
            />
          ) : (
            <p className='text-base-content/60'>
              <Trans>Add a drink to start.</Trans>
            </p>
          )}
        </Card>
        <Card sm={12} title={t`On the machine`}>
          <Preview
            drinks={drinks}
            profilesById={profilesById}
            focusIndex={Math.max(0, editingIndex)}
          />
          {firstError && firstError.id !== editingId && (
            <p className='text-error text-sm'>{t`Fix ${blockingName} before saving.`}</p>
          )}
        </Card>
      </div>
    </>
  );
}
