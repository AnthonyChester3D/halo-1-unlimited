// h1u.js: Halo 1 Unlimited's additions to the dedicated server's page. The page itself (app.js, index.html,
// app.css) is OpenCE's; these live in their own files so OpenCE's updates to it merge cleanly. app.js calls two
// hooks (window.h1uServerUi.pickers and .rotation) with a few of its own functions; nothing else of it is touched.
//
// - The rotation's map list: a folder map linked to a Custom Edition map (/api/maps' "link") and that map are one
//   entry, in yellow, under the folder map's title (its info.txt's first line); choosing it adds the Custom Edition
//   map, which the server hosts linked. Other copies keep their own entries, with where they come from.
// - Filter buttons (All, Linked, Folder, Custom, Halo's, Campaign) and a search box above the map list.
// - The campaign's levels (/api/maps' kind "campaign": Halo's, by their level's path, and folder maps' levels) play as
//   co-op only: choosing one offers the gametype "coop" alone (a Campaign group of the gametype list, hidden for the
//   other maps). They aren't offered to the pool (the server refuses levels there).
// - The gametype list: the gametypes the chosen map has first (a folder map's info.txt "Gametypes:" line; Halo's
//   maps have them all), the others marked "(no flags)" but still there to choose.
// - Edit on each rotation slot: the slot in the add row, ADD becomes UPDATE (with CANCEL); the slot is replaced in
//   place.
// - A Playlist tab: the rotation in order, or a pool of maps played at random (server.playlist, server.pool:
//   /api/pool). The pool is a grid: a map a row, a gametype a column (the columns chosen above it), a tick where that
//   map plays that gametype; a tick the map can't take is greyed (its flags: what the server saw when it loaded the
//   map, /api/maps' "supports", else its info.txt's "Gametypes:"; Halo's maps take them all). Each row says who can
//   join it: Crossplay (Xboxes and PCs: Halo's maps, and folder maps linked to a Custom Edition map), Xbox only (a
//   folder map with no link), PC only (a Custom Edition map no folder map links).
// - The gametype editor's form (the Gametypes tab): the fields in sections (Game, Respawning, Players, Weapons,
//   Vehicles, Objective) with plain labels and choices; each field's first choice is its default, the base gametype's
//   value (/api/gametypes builtin_values); fields that do nothing with the others' values are greyed, saying why (the
//   vehicle set only with Vehicles come from: The vehicle set, the counts only with Counts I choose...); what the file
//   changes is marked, with a button back to the default, and "Show only what differs". The file's text beside it
//   stays the file: a change writes one line, its other lines kept.
// - A Bots panel on the Status tab (admins): server.bots as a choice (off, fill to N players, N bots, the map's
//   suggested players, the server's most) and a number, the bots' difficulty, and even teams (server.bots_even_teams),
//   saved through /api/settings; the server takes the change within 2 seconds.

'use strict';

// ---------- logic (node tests: tools/server_ui_tests)

const H1U_ENGINES = ['slayer', 'ctf', 'king', 'oddball', 'race'];

// a "Gametypes:" line's engines (as hmp_browse.c reads it on the Xbox): a Set, or null when the map doesn't say
function h1uGametypesIn(text) {
  if (typeof text !== 'string' || !text.trim()) return null;
  const found = new Set();
  const words = text.toLowerCase().split(/[^a-z0-9]+/).filter(Boolean);
  for (const word of words) {
    if (word === 'ctf' || word === 'capture') found.add('ctf');
    else if (word === 'king' || word === 'hill' || word === 'koth') found.add('king');
    else if (word === 'oddball' || word === 'ball') found.add('oddball');
    else if (word === 'race') found.add('race');
    else if (word === 'slayer') found.add('slayer');
  }
  return found.size ? found : null;
}

// server.bots's text as the Bots panel's choice and number: {mode: off|fill|count|suggested|max, count}
const H1U_BOT_MODES = [['off', 'Off'], ['fill', 'Fill the game up to'], ['count', 'A number of bots'],
  ['suggested', "The map's suggested players"], ['max', "The server's most players"]];
function h1uBotsParse(text) {
  const value = String(text ?? '').trim().toLowerCase();
  const number = (value.match(/\d+/) || [''])[0];
  if (!value || value === 'off') return { mode: 'off', count: 8 };
  if (value === 'suggested' || value === 'max') return { mode: value, count: 8 };
  if (value.startsWith('fill')) return number && Number(number) > 0 ? { mode: 'fill', count: Number(number) } : { mode: 'off', count: 8 };
  if (/^\d+$/.test(value)) return Number(value) > 0 ? { mode: 'count', count: Number(value) } : { mode: 'off', count: 8 };
  return { mode: 'off', count: 8 };
}
// ... and back: the text server.bots takes, or null when the number isn't one (1 to most)
function h1uBotsText(mode, count, most = 16) {
  if (mode === 'off' || mode === 'suggested' || mode === 'max') return mode;
  const n = Number(String(count ?? '').trim());
  const top = mode === 'count' ? Math.min(15, most) : most;
  if (!Number.isInteger(n) || n < 1 || n > top) return null;
  return mode === 'fill' ? `fill ${n}` : String(n);
}

// /api/maps' maps as the list shows them: {token, label, kind: linked|folder|custom|stock|campaign, gametypes: Set|null,
// search}, by label
function h1uMapItems(maps, mapToken, titleOf) {
  const list = Array.isArray(maps) ? maps : [];
  const customTokens = new Set(list.filter((map) => map.kind === 'custom').map((map) => mapToken(map).toLowerCase()));
  const linked = new Set();
  const items = [];
  const titleCount = {};
  for (const map of list) {
    if (map.kind === 'folder') titleCount[titleOf(map).toLowerCase()] = (titleCount[titleOf(map).toLowerCase()] || 0) + 1;
  }
  for (const map of list) {
    if (map.kind !== 'folder') continue;
    const link = typeof map.link === 'string' ? map.link : '';
    const gametypes = h1uGametypesIn(map.gametypes);
    const title = titleOf(map);
    const where = titleCount[title.toLowerCase()] > 1 ? ` ${map.name.replace(/^\+/, '')}` : '';
    if (link && customTokens.has(link.toLowerCase())) {
      linked.add(link.toLowerCase());
      items.push({ token: link, label: `${title} (linked${where ? ':' + where : ''})`, kind: 'linked', gametypes,
        search: `${title} ${map.name} ${link}`.toLowerCase() });
    } else {
      items.push({ token: mapToken(map), label: `${title} (folder map${where ? ':' + where : ''})`, kind: 'folder', gametypes,
        search: `${title} ${map.name}`.toLowerCase() });
    }
  }
  for (const map of list) {
    if (map.kind === 'folder') continue;
    const token = mapToken(map);
    if (map.kind === 'campaign') {
      // (a level by its path, levels\a10\a10, or a folder map's key)
      const level = String(map.name || '').startsWith('+') ? map.name : String(map.level || `levels\\${map.name}\\${map.name}`);
      items.push({ token: level, label: `${titleOf(map)} (campaign)`, kind: 'campaign', gametypes: new Set(['coop']),
        search: `${titleOf(map)} ${map.name} campaign co-op coop`.toLowerCase() });
      continue;
    }
    if (map.kind === 'custom') {
      if (linked.has(token.toLowerCase())) continue;
      items.push({ token, label: `${titleOf(map)} (custom)`, kind: 'custom', gametypes: null,
        search: `${map.name} ${titleOf(map)}`.toLowerCase() });
    } else {
      items.push({ token, label: `${titleOf(map)} (Halo's)`, kind: 'stock', gametypes: new Set(H1U_ENGINES),
        search: `${titleOf(map)} ${map.name}`.toLowerCase() });
    }
  }
  return items.sort((a, b) => a.label.localeCompare(b.label));
}

function h1uFilterItems(items, filter, search) {
  const text = String(search || '').trim().toLowerCase();
  return items.filter((item) => (filter === 'all' || item.kind === filter) && (!text || item.search.includes(text)));
}

// ---------- the playlist's logic

const H1U_ENGINE_BITS = { ctf: 1, slayer: 2, oddball: 4, king: 8, race: 16 };
const H1U_DEFAULT_COLUMNS = ['slayer', 'team_slayer', 'ctf', 'king', 'oddball', 'race'];

// who can join a map item (h1uMapItems' kind): crossplay, xbox, pc
function h1uWhoJoins(kind) {
  return kind === 'linked' || kind === 'stock' ? 'crossplay' : kind === 'folder' ? 'xbox' : 'pc';
}

// the engines a pool map takes: the server's own look at it when it loaded it (/api/maps' "supports", the engines'
// bits, on the map or the folder map linked to it), else the item's info.txt gametypes, else null (not known:
// every gametype allowed)
function h1uSupports(item, maps) {
  const list = Array.isArray(maps) ? maps : [];
  const token = String((item && item.token) || '').toLowerCase();
  const related = list.filter((entry) => {
    const name = String(entry.name || '').toLowerCase();
    return name === token || 'custom_maps\\' + name === token ||
      (entry.kind === 'folder' && String(entry.link || '').toLowerCase() === token);
  });
  const bits = related.filter((entry) => typeof entry.supports === 'number').map((entry) => entry.supports);
  if (bits.length) {
    return new Set(Object.keys(H1U_ENGINE_BITS).filter((engine) => bits.some((b) => (b & H1U_ENGINE_BITS[engine]) !== 0)));
  }
  return item && item.gametypes ? new Set(item.gametypes) : null;
}

// the pool as PUT /api/pool takes it, from the page's rows ({token, gametypes: Set|Array})
function h1uPoolBody(playlist, recent, columns, rows) {
  return {
    playlist: playlist === 'pool' ? 'pool' : 'rotation',
    recent: Math.max(0, Math.min(16, Number(recent) || 0)),
    columns: columns.slice(),
    maps: rows.filter((row) => row.gametypes.size || row.gametypes.length)
      .map((row) => ({ map: row.token, gametypes: Array.from(row.gametypes) })),
  };
}

// ---------- the page

// ---------- the gametype editor (Llama, 2026-12-08: "super messy and confusing"): the schema's fields in sections a
// player would look for them in, plain labels and choices, each field's default (the base's value, /api/gametypes
// builtin_values) shown, fields that do nothing with the others' values greyed with why, and what differs from the base

const H1U_GAMETYPE_TITLES = { slayer: 'Slayer', team_slayer: 'Team Slayer', slayer_pro: 'Slayer Pro', ctf: 'CTF',
  ironctf: 'Iron CTF', ctf_pro: 'CTF Pro', team_oddball: 'Team Ball', team_king: 'Team King', reverse_tag: 'Reverse Tag',
  accumulation: 'Accumulate', swat: 'SWAT' };

// a built-in gametype's name as the lobby shows it
function h1uGametypeTitle(name) {
  const text = String(name || '');
  return H1U_GAMETYPE_TITLES[text] || text.split('_').filter(Boolean)
    .map((word) => (word === 'ctf' ? 'CTF' : word.charAt(0).toUpperCase() + word.slice(1))).join(' ');
}

const H1U_TEAMS_NEEDED = { key: 'teams', is: [true], why: 'Only in team games (Teams on)' };
const H1U_SET_NEEDED = { key: 'team_vehicles', is: ['gametype'], why: 'Only when Vehicles come from: Vehicle set' };
const H1U_COUNTS_NEEDED = { key: 'team_vehicles', is: ['custom'], why: 'Only when Vehicles come from: My own counts' };
const H1U_LOADOUT_NEEDED = { key: 'loadout', is: ['custom'], why: 'Only when Starting weapons: My choice' };

// the editor's sections: a row a field (key), its label, unit, what 0 means, a boolean shown the other way round (no_...),
// the other field and values it needs to do anything, and the engines it's shown for
const H1U_GAMETYPE_SECTIONS = [
  { title: 'Game', rows: [
    { key: 'teams', label: 'Teams', help: 'Players play in two teams' },
    { key: 'score_to_win', label: 'Score to win', zero: 'No limit' },
    { key: 'time_limit', label: 'Time limit', unit: 'minutes', zero: 'No limit' },
    { key: 'lives', label: 'Lives', zero: 'Unlimited' },
    { key: 'auto_team_balance', label: 'Auto team balance', needs: H1U_TEAMS_NEEDED },
    { key: 'odd_man_out', label: 'Odd man out' },
  ] },
  { title: 'Respawning', rows: [
    { key: 'respawn_time', label: 'Respawn time', unit: 'seconds' },
    { key: 'respawn_time_growth', label: 'Added each death', unit: 'seconds' },
    { key: 'suicide_penalty', label: 'Suicide penalty', unit: 'seconds' },
    { key: 'friendly_fire_penalty', label: 'Team kill penalty', unit: 'seconds', needs: H1U_TEAMS_NEEDED },
  ] },
  { title: 'Players', rows: [
    { key: 'health', label: 'Health', unit: '%' },
    { key: 'no_shields', label: 'Shields', invert: true, help: "Players' energy shields" },
    { key: 'invisible', label: 'Always camouflaged' },
    { key: 'hardcore', label: 'Hardcore' },
    { key: 'friendly_fire', label: 'Friendly fire', needs: H1U_TEAMS_NEEDED },
    { key: 'friend_indicators', label: 'Teammate markers', needs: H1U_TEAMS_NEEDED },
    { key: 'radar', label: 'Motion tracker' },
    { key: 'radar_players', label: 'Motion tracker shows', needs: { key: 'radar', is: [true], why: 'Only with the motion tracker on' } },
  ] },
  { title: 'Weapons', rows: [
    { key: 'weapon_set', label: 'Weapon set' },
    { key: 'no_map_weapons', label: 'Weapons on the map', invert: true, help: 'Weapons and grenades lying about the map' },
    { key: 'generic_equipment', label: 'Same starting weapons on every map' },
    { key: 'loadout', label: 'Starting weapons', help: 'What players spawn with: the weapon set\'s, or the two you choose below' },
    { key: 'primary_weapon', label: 'First weapon', needs: H1U_LOADOUT_NEEDED },
    { key: 'secondary_weapon', label: 'Second weapon', needs: H1U_LOADOUT_NEEDED },
    { key: 'spawn_grenades', label: 'Spawn with grenades', help: 'The map\'s starting grenades; checked at each spawn, so a game that grows past 16 players changes from the next spawn on' },
    { key: 'infinite_grenades', label: 'Infinite grenades' },
  ] },
  { title: 'Vehicles', rows: [
    { key: 'team_vehicles', label: 'Vehicles come from', help: 'Halo\'s vehicle set (and the categories below), every vehicle the map places (as Halo PC does), or your own counts' },
    { key: 'vehicle_set', label: 'Vehicle set', needs: H1U_SET_NEEDED, help: 'Halo\'s choice: All is every vehicle the map places for this gametype' },
    { key: 'light_vehicles', label: 'Light (Ghosts...)', needs: H1U_SET_NEEDED, help: 'For each team: all on the map, none, or that many, picked at random each game' },
    { key: 'medium_vehicles', label: 'Medium (Warthogs...)', needs: H1U_SET_NEEDED, help: 'For each team: all on the map, none, or that many, picked at random each game' },
    { key: 'heavy_vehicles', label: 'Heavy (Scorpions...)', needs: H1U_SET_NEEDED, help: 'For each team: all on the map, none, or that many, picked at random each game' },
    { key: 'flying_vehicles', label: 'Flying (Banshees...)', needs: H1U_SET_NEEDED, help: 'For each team: all on the map, none, or that many, picked at random each game' },
    { key: 'turrets', label: 'Turrets', needs: H1U_SET_NEEDED, help: 'For each team: all on the map, none, or that many, picked at random each game' },
    { key: 'warthogs', label: 'Warthogs', unit: 'a team', needs: H1U_COUNTS_NEEDED, help: ' ' },
    { key: 'rocket_warthogs', label: 'Rocket Warthogs', unit: 'a team', needs: H1U_COUNTS_NEEDED, help: ' ' },
    { key: 'ghosts', label: 'Ghosts', unit: 'a team', needs: H1U_COUNTS_NEEDED, help: ' ' },
    { key: 'scorpions', label: 'Scorpions', unit: 'a team', needs: H1U_COUNTS_NEEDED, help: ' ' },
    { key: 'banshees', label: 'Banshees', unit: 'a team', needs: H1U_COUNTS_NEEDED, help: ' ' },
    { key: 'gun_turrets', label: 'Gun turrets', unit: 'a team', needs: H1U_COUNTS_NEEDED, help: ' ' },
    { key: 'vehicle_respawn_time', label: 'Vehicle respawn', unit: 'seconds', zero: 'Never' },
    { key: 'shared_vehicles', label: 'Shared vehicles' },
  ] },
  { title: 'Objective', rows: [
    { key: 'goal_radar', label: 'Objective shown by', engines: ['ctf', 'king', 'oddball', 'race'] },
    { key: 'assault', label: 'Single flag (one team attacks)' },
    { key: 'single_flag_time', label: 'Single flag turn', unit: 'seconds', needs: { key: 'assault', is: [true], why: 'Only in single flag games' } },
    { key: 'reset_on_capture', label: 'Both flags reset on a capture' },
    { key: 'flag_must_reset', label: 'Dropped flag waits for its timer' },
    { key: 'flag_at_home_to_score', label: 'Own flag must be home to score' },
    { key: 'no_death_bonus', label: 'Death bonus', invert: true, help: 'Each death makes that player faster, up to 1.5x (Halo\'s catch-up for whoever is losing)' },
    { key: 'no_kill_penalty', label: 'Kill penalty', invert: true, help: 'Each kill makes the killer slower, down to 0.9x' },
    { key: 'kill_in_order', label: 'Kill in order' },
    { key: 'moving_hill', label: 'Moving hill' },
    { key: 'ball_type', label: 'Ball game' },
    { key: 'ball_spawn_count', label: 'Balls' },
    { key: 'random_start', label: 'Ball starts somewhere random' },
    { key: 'ball_spawn_delay', label: 'Ball respawn delay' },
    { key: 'speed_with_ball', label: "Carrier's speed" },
    { key: 'trait_with_ball', label: "Carrier's trait" },
    { key: 'trait_without_ball', label: "Everyone else's trait" },
    { key: 'race_type', label: 'Race type' },
    { key: 'team_scoring', label: "A team's score", needs: H1U_TEAMS_NEEDED },
  ] },
];

const H1U_TRAITS = ['None', 'Camouflage', 'Extra damage', 'Damage resistant'];
// whole-number fields whose numbers are choices (game_engine_oddball.c, game_engine_race.c)
const H1U_NAMED_NUMBERS = {
  ball_type: ['Normal', 'Reverse tag', 'Juggernaut'],
  speed_with_ball: ['Slow', 'Normal', 'Fast'],
  trait_with_ball: H1U_TRAITS,
  trait_without_ball: H1U_TRAITS,
  race_type: ['Normal', 'Any order', 'Rally'],
  team_scoring: ["The team's lowest", "The team's highest", "The team's total"],
};
const H1U_CHOICE_LABELS = {
  vehicle_set: { default: 'All', none: 'None', warthog: 'Warthogs', ghost: 'Ghosts', scorpion: 'Scorpions' },
  team_vehicles: { gametype: 'Vehicle set', pc: 'Everything on the map', custom: 'My own counts' },
  goal_radar: { motion_tracker: 'Motion tracker', nav_point: 'Waypoint', none: 'Not shown' },
  radar_players: { all: 'Everyone', friends: 'Teammates only', none: 'Nobody' },
  loadout: { category: 'Weapon set', custom: 'My choice' },
  weapon_set: { normal: 'Normal' },
  spawn_grenades: { always: 'Always', up_to_16: 'Only up to 16 players', never: 'Never' },
};
const H1U_CATEGORY_KEYS = ['light_vehicles', 'medium_vehicles', 'heavy_vehicles', 'flying_vehicles', 'turrets'];
const H1U_COUNT_KEYS = ['warthogs', 'ghosts', 'scorpions', 'rocket_warthogs', 'banshees', 'gun_turrets'];

// a choice's label: the field's own words, a vehicle category's count, else the word in plain letters
function h1uChoiceLabel(key, value) {
  const word = String(value);
  if (H1U_CHOICE_LABELS[key] && H1U_CHOICE_LABELS[key][word]) return H1U_CHOICE_LABELS[key][word];
  if (H1U_CATEGORY_KEYS.includes(key)) return word === 'all' ? 'All' : word === 'none' ? 'None' : `${word} a team`;
  const plain = word.replace(/_/g, ' ');
  return plain.charAt(0).toUpperCase() + plain.slice(1);
}

// a number as an empty box's placeholder shows it: its 0's word, else the number (the unit is beside the box)
function h1uPlaceholder(row, value) {
  if (value === undefined || value === null) return '';
  return value === 0 && row.zero ? row.zero : String(value);
}

// a value as the editor shows it (a row's unit, its 0, its booleans shown the other way round)
function h1uValueText(row, value) {
  if (value === undefined || value === null) return '?';
  if (row.kind === 'boolean') return (row.invert ? !value : value) ? 'On' : 'Off';
  if (row.kind === 'named') return H1U_NAMED_NUMBERS[row.key][value] || String(value);
  if (row.kind === 'choice') return h1uChoiceLabel(row.key, value);
  if (value === 0 && row.zero) return row.zero;
  return row.unit ? `${value} ${row.unit}` : String(value);
}

// the editor's model: fields (app.js's gametypeFields: this base's engine's, each with its table), the base's values
// (builtin_values[base]), the file (app.js's parseToml) -> sections of rows (the value the file gives, the default, the
// value that plays, greyed and why), the file's lines no field knows, and how many fields the file sets
function h1uGametypeModel(fields, baseValues, parsed, engine) {
  const values = (parsed && parsed.values) || { '': {} };
  const base = baseValues || {};
  const byKey = new Map((fields || []).map((field) => [field.key, field]));
  const fromFile = (field) => {
    const table = values[field.table] || {};
    if (Object.prototype.hasOwnProperty.call(table, field.key)) return { value: table[field.key], key: field.key };
    if (field.alias && Object.prototype.hasOwnProperty.call(table, field.alias)) return { value: table[field.alias], key: field.alias };
    return null;
  };
  const playing = {};
  for (const field of byKey.values()) {
    const given = fromFile(field);
    playing[field.key] = given ? given.value : base[field.key];
  }
  // (the server's own rules: a count given without team_vehicles makes the vehicles custom; CTF always has teams)
  if (byKey.has('team_vehicles') && !fromFile(byKey.get('team_vehicles')) &&
    H1U_COUNT_KEYS.some((key) => byKey.has(key) && fromFile(byKey.get(key)))) playing.team_vehicles = 'custom';
  if (engine === 'ctf') playing.teams = true;
  const makeRow = (spec, field) => {
    const given = fromFile(field);
    const kind = field.type === 'boolean' ? 'boolean' : field.type === 'choice' ? 'choice' :
      H1U_NAMED_NUMBERS[field.key] ? 'named' : 'number';
    let options = null;
    if (kind === 'boolean') options = spec.invert ? [[false, 'On'], [true, 'Off']] : [[true, 'On'], [false, 'Off']];
    else if (kind === 'choice') options = (field.choices || []).map((choice) => [choice, h1uChoiceLabel(field.key, choice)]);
    else if (kind === 'named') {
      options = [];
      for (let number = field.min == null ? 0 : field.min; number <= (field.max == null ? 0 : field.max); number++) {
        options.push([number, H1U_NAMED_NUMBERS[field.key][number] || String(number)]);
      }
    }
    const row = { ...spec, field, kind, options, set: !!given, fileKey: given ? given.key : field.key,
      value: given ? given.value : undefined, baseValue: base[field.key], playing: playing[field.key],
      help: (spec.help === undefined ? field.description || '' : spec.help).trim(), off: null };
    if (spec.needs && byKey.has(spec.needs.key) && !spec.needs.is.includes(playing[spec.needs.key])) row.off = spec.needs.why;
    if (field.key === 'teams' && engine === 'ctf') row.off = 'CTF always has teams';
    return row;
  };
  const used = new Set();
  const sections = [];
  for (const section of H1U_GAMETYPE_SECTIONS) {
    const rows = [];
    for (const spec of section.rows) {
      const field = byKey.get(spec.key);
      if (field) used.add(spec.key);
      if (!field || (spec.engines && !spec.engines.includes(engine))) continue;
      rows.push(makeRow(spec, field));
    }
    if (rows.length) sections.push({ title: section.title, rows });
  }
  // (fields the sections don't name yet, a server's newer rules: shown as the schema says)
  const others = [...byKey.values()].filter((field) => !used.has(field.key))
    .map((field) => makeRow({ key: field.key, label: field.key.replace(/_/g, ' ') }, field));
  if (others.length) sections.push({ title: 'Other', rows: others });
  const known = new Set();
  for (const field of byKey.values()) {
    known.add(`${field.table}.${field.key}`);
    if (field.alias) known.add(`${field.table}.${field.alias}`);
  }
  const unknown = [];
  for (const [table, entries] of Object.entries(values)) {
    for (const key of Object.keys(entries)) {
      if (table === '' && (key === 'base' || key === 'name')) continue;
      if (!known.has(`${table}.${key}`)) unknown.push(table ? `[${table}] ${key}` : key);
    }
  }
  const changed = sections.reduce((count, section) => count + section.rows.filter((row) => row.set).length, 0);
  return { sections, unknown, changed };
}

function h1uServerUi(root) {
  const doc = root.document;
  const $ = (id) => doc.getElementById(id);
  const state = { filter: 'all', search: '', items: [], editing: null, api: null, gametypeChangedOnly: false };
  const FILTERS = [['all', 'All'], ['linked', 'Linked'], ['folder', 'Folder'], ['custom', 'Custom'], ['stock', "Halo's"],
    ['campaign', 'Campaign']];

  function fillMaps() {
    const api = state.api;
    const select = $('add-map');
    if (!api || !select) return;
    const keep = select.value;
    const shown = h1uFilterItems(state.items, state.filter, state.search);
    select.replaceChildren(...shown.map((item) => {
      const node = api.option(item.token, item.label, item.token === keep);
      if (item.kind === 'linked') node.className = 'h1u-linked';
      return node;
    }));
    if (!shown.length) select.appendChild(api.option('', 'No maps match', true, true));
    markGametypes();
  }

  function chosenItem() {
    const select = $('add-map');
    return select ? state.items.find((item) => item.token === select.value) : null;
  }

  // (the chosen map's gametypes first in each group, the others marked)
  function markGametypes() {
    const api = state.api;
    const select = $('add-gametype');
    const mapSelect = $('add-map');
    if (!api || !select) return;
    const item = chosenItem();
    if (mapSelect) mapSelect.classList.toggle('h1u-linked', !!item && item.kind === 'linked');
    const files = (api.page.gametypes && api.page.gametypes.files) || [];
    const builtin = (api.page.gametypes && api.page.gametypes.builtin) || [];
    // (a campaign level: co-op alone; any other map: everything but co-op)
    let coop = select.querySelector('optgroup.h1u-campaign');
    if (!coop) {
      coop = api.h('optgroup', { class: 'h1u-campaign', attrs: { label: 'Campaign' } }, [api.option('coop', 'coop (co-op)')]);
      select.appendChild(coop);
    }
    const campaign = !!item && item.kind === 'campaign';
    for (const group of select.querySelectorAll('optgroup')) {
      const hide = (group === coop) !== campaign;
      group.hidden = hide;
      for (const node of group.querySelectorAll('option')) {
        node.hidden = hide;
        node.disabled = hide;
      }
    }
    if (campaign) select.value = 'coop';
    else if (select.value === 'coop' || !select.value) {
      const first = select.querySelector('optgroup:not(.h1u-campaign) option');
      if (first) select.value = first.value;
    }
    for (const group of select.querySelectorAll('optgroup:not(.h1u-campaign)')) {
      const options = Array.from(group.querySelectorAll('option'));
      for (const node of options) {
        if (!node.dataset.h1uText) node.dataset.h1uText = node.textContent;
        const file = files.find((entry) => entry.name === node.value);
        const engine = api.engineOf(file ? file.base : node.value, builtin);
        const supported = !item || !item.gametypes || !engine || item.gametypes.has(engine);
        node.dataset.h1uSupported = supported ? '1' : '0';
        node.textContent = node.dataset.h1uText + (supported ? '' : ' (no flags)');
        node.classList.toggle('h1u-unsupported', !supported);
      }
      options.sort((a, b) => Number(b.dataset.h1uSupported) - Number(a.dataset.h1uSupported));
      for (const node of options) group.appendChild(node);
    }
  }

  function ensureBar() {
    const api = state.api;
    const form = $('rotation-add');
    if (!api || !form || $('h1u-map-bar')) return;
    const buttons = FILTERS.map(([key, text]) => api.h('button', { type: 'button', class: 'small' + (key === state.filter ? ' h1u-on' : ''),
      text, data: { filter: key }, listen: { click: () => {
        state.filter = key;
        for (const node of doc.querySelectorAll('#h1u-map-bar button')) node.classList.toggle('h1u-on', node.dataset.filter === key);
        fillMaps();
      } } }));
    const search = api.h('input', { type: 'search', placeholder: 'Search maps', id: 'h1u-map-search',
      listen: { input: (event) => { state.search = event.target.value; fillMaps(); } } });
    form.parentNode.insertBefore(api.h('div', { id: 'h1u-map-bar', class: 'h1u-map-bar' }, [...buttons, search]), form);
    $('add-map').addEventListener('change', markGametypes);
    // (an edit's UPDATE: the slot replaced, before app.js's submit, which would add one)
    doc.addEventListener('submit', (event) => {
      if (event.target !== form || state.editing === null) return;
      event.preventDefault();
      event.stopImmediatePropagation();
      try {
        const entries = state.api.page.rotation.entries.slice();
        entries[state.editing] = state.api.makeEntry($('add-map').value, $('add-gametype').value, $('add-rules').value);
        stopEditing();
        state.api.editRotation(entries);
        $('add-rules').value = '';
      } catch (error) {
        state.api.toast(error.message, true);
      }
    }, true);
  }

  function addButton() {
    return $('rotation-add') && $('rotation-add').querySelector('button[type="submit"], button:not([type])');
  }

  function stopEditing() {
    state.editing = null;
    const button = addButton();
    if (button) button.textContent = 'Add';
    const cancel = $('h1u-edit-cancel');
    if (cancel) cancel.remove();
    for (const row of doc.querySelectorAll('#rotation li.h1u-editing')) row.classList.remove('h1u-editing');
  }

  function startEditing(index) {
    const api = state.api;
    const entry = api.page.rotation.entries[index];
    if (!entry) return;
    state.editing = index;
    // (the slot's map in the list: shown whatever the filter and search, so it can be chosen)
    state.filter = 'all';
    state.search = '';
    for (const node of doc.querySelectorAll('#h1u-map-bar button')) node.classList.toggle('h1u-on', node.dataset.filter === 'all');
    if ($('h1u-map-search')) $('h1u-map-search').value = '';
    fillMaps();
    const mapSelect = $('add-map');
    const wanted = String(entry.map || '').toLowerCase();
    const match = Array.from(mapSelect.options).find((node) => node.value.toLowerCase() === wanted ||
      node.value.toLowerCase() === 'custom_maps\\' + wanted);
    if (match) mapSelect.value = match.value;
    else mapSelect.appendChild(api.option(entry.map, `${entry.map} (as written)`, true));
    markGametypes();
    if (entry.gametype) $('add-gametype').value = entry.gametype;
    const rules = String(entry.text || '').split('+').slice(1).join('+');
    $('add-rules').value = rules;
    const button = addButton();
    if (button) {
      button.textContent = 'Update';
      if (!$('h1u-edit-cancel')) {
        button.parentNode.insertBefore(api.h('button', { type: 'button', id: 'h1u-edit-cancel', class: 'small', text: 'Cancel',
          listen: { click: () => { stopEditing(); $('add-rules').value = ''; } } }), button.nextSibling);
      }
    }
    const rows = doc.querySelectorAll('#rotation li');
    for (let k = 0; k < rows.length; k++) rows[k].classList.toggle('h1u-editing', k === index);
    $('rotation-add').scrollIntoView({ block: 'nearest' });
  }

  // ---------- the Playlist tab (/api/pool)

  const pool = { loaded: false, playlist: 'rotation', recent: 3, columns: [], rows: [], dirty: false, filter: 'all',
    search: '', next: null, active: false, saved: null };
  const WHO = { crossplay: 'Crossplay', xbox: 'Xbox only', pc: 'PC only', missing: 'Not on this server' };
  const POOL_FILTERS = [['all', 'All'], ['crossplay', 'Crossplay'], ['xbox', 'Xbox only'], ['pc', 'PC only']];

  // (the tab and its panel, put in before app.js wires the tabs, so it treats it as its own)
  function addPlaylistTab() {
    const rotationTab = doc.querySelector('[data-tab="rotation"]');
    const main = doc.querySelector('main');
    if (!rotationTab || !main || doc.getElementById('tab-playlist')) return;
    const button = doc.createElement('button');
    button.setAttribute('role', 'tab');
    button.setAttribute('data-tab', 'playlist');
    button.textContent = 'Playlist';
    rotationTab.parentNode.insertBefore(button, rotationTab);
    const section = doc.createElement('section');
    section.id = 'tab-playlist';
    section.className = 'tab';
    section.setAttribute('role', 'tabpanel');
    section.hidden = true;
    const rotationSection = doc.getElementById('tab-rotation');
    main.insertBefore(section, rotationSection || main.firstChild);
  }
  addPlaylistTab();

  const poolItems = () => state.items.filter((item) => item.kind !== 'campaign');
  const itemOf = (token) => poolItems().find((item) => item.token.toLowerCase() === String(token).toLowerCase()) || null;

  function poolFiles(api) { return (api.page.gametypes && api.page.gametypes.files) || []; }
  function poolBuiltin(api) { return (api.page.gametypes && api.page.gametypes.builtin) || []; }

  // every gametype there is: the files (the player's own) first, then the built-ins
  function allGametypes(api) {
    const files = poolFiles(api).map((file) => ({ name: file.name, base: file.base, file: true }));
    const builtin = poolBuiltin(api).map((item) => (typeof item === 'string' ? item : item && item.name)).filter(Boolean)
      .map((name) => ({ name, base: name, file: false }));
    return files.concat(builtin);
  }

  function engineFor(api, gametype) {
    const file = poolFiles(api).find((entry) => entry.name === gametype);
    return api.engineOf(file ? file.base : gametype, poolBuiltin(api));
  }

  function defaultColumns(api) {
    const files = poolFiles(api).map((file) => file.name);
    if (files.length) return files;
    const names = new Set(allGametypes(api).map((g) => g.name));
    return H1U_DEFAULT_COLUMNS.filter((name) => names.has(name));
  }

  async function loadPool(api) {
    if (!state.items.length) state.items = h1uMapItems(api.page.maps, api.mapToken, api.titleOf);
    const result = await api.call('GET', '/api/pool');
    if (!result.ok) {
      renderPool(api, result.status === 404 ? 'This server has no map pool (an older build).' : 'The pool could not be read.');
      return;
    }
    takePool(api, result.data);
    renderPool(api);
  }

  function takePool(api, data) {
    pool.playlist = data.playlist === 'pool' ? 'pool' : 'rotation';
    pool.recent = Number.isFinite(data.recent) ? data.recent : 3;
    pool.columns = Array.isArray(data.columns) && data.columns.length ? data.columns.slice() : defaultColumns(api);
    pool.rows = (Array.isArray(data.maps) ? data.maps : []).map((map) => ({ token: map.map,
      gametypes: new Set(Array.isArray(map.gametypes) ? map.gametypes : []),
      rejected: Array.isArray(map.rejected) ? map.rejected : [] }));
    pool.next = data.next || null;
    pool.active = !!data.active;
    pool.dirty = false;
    pool.loaded = true;
  }

  function changed(api) {
    pool.dirty = true;
    renderPool(api);
  }

  function nowText() {
    if (pool.dirty) return 'Changes not saved yet.';
    if (pool.playlist === 'rotation') return 'The Rotation tab\'s list plays, in order.';
    if (!pool.active) return 'The pool has nothing that can be played: the rotation plays.';
    if (pool.next) {
      const item = itemOf(pool.next.map);
      return `The pool plays at random. Next game: ${item ? item.label : pool.next.map}, ${pool.next.gametype}.`;
    }
    return 'The pool plays at random.';
  }

  function renderPool(api, problem) {
    const section = doc.getElementById('tab-playlist');
    if (!section) return;
    const h = api.h;
    const admin = api.admin;
    if (problem) {
      section.replaceChildren(h('div', { class: 'panel' }, [h('h2', { text: 'Playlist' }), h('p', { class: 'note', text: problem })]));
      return;
    }
    const radio = (value, text) => h('label', { class: 'h1u-choice' }, [h('input', { type: 'radio', name: 'h1u-playlist', value,
      checked: pool.playlist === value, disabled: !admin, listen: { change: () => { pool.playlist = value; changed(api); } } }), ' ' + text]);
    const recent = h('input', { type: 'number', min: 0, max: 16, value: String(pool.recent), id: 'h1u-recent', disabled: !admin,
      listen: { change: (event) => { pool.recent = Math.max(0, Math.min(16, Number(event.target.value) || 0)); changed(api); } } });
    const modePanel = h('div', { class: 'panel wide' }, [
      h('h2', { text: 'Playlist' }),
      h('div', { class: 'h1u-mode' }, [radio('rotation', 'The rotation, in order (the Rotation tab)'),
        radio('pool', 'The pool below, at random')]),
      h('label', { class: 'h1u-choice' }, ['The pool doesn\'t repeat the last ', recent, ' maps (while it has others).']),
      h('p', { class: 'note', id: 'h1u-playlist-now', text: nowText() })]);

    // (the columns: every gametype, ticked when it's a column)
    const columnSet = new Set(pool.columns);
    const chips = allGametypes(api).map((g) => h('label', { class: 'h1u-chip' + (g.file ? ' h1u-file' : '') }, [
      h('input', { type: 'checkbox', checked: columnSet.has(g.name), disabled: !admin, listen: { change: (event) => {
        if (event.target.checked) pool.columns.push(g.name);
        else pool.columns = pool.columns.filter((name) => name !== g.name);
        changed(api);
      } } }), ' ' + g.name + (g.file ? ` (${g.base})` : '')]));
    const columnsPanel = h('div', { class: 'panel wide' }, [
      h('h2', { text: 'Gametype columns' }),
      h('p', { class: 'note', text: 'The gametypes the pool\'s grid shows. Make your own (with the settings you want) in the Gametypes tab; ' +
        'they come first here.' }),
      h('div', { class: 'h1u-chips' }, chips)]);

    // (the grid)
    const head = h('tr', {}, [h('th', { text: 'Map' }), h('th', { text: 'Who can join' })]
      .concat(pool.columns.map((name) => h('th', { text: name, title: engineFor(api, name) || '' })))
      .concat([h('th', { text: '' })]));
    const body = pool.rows.map((row, index) => {
      const item = itemOf(row.token);
      // (a map the server hasn't: its pairs are refused, so it can't be saved until it's there or removed)
      const who = item ? h1uWhoJoins(item.kind) : 'missing';
      const supports = h1uSupports(item || { token: row.token, gametypes: null }, api.page.maps);
      const hidden = Array.from(row.gametypes).filter((name) => !columnSet.has(name));
      const rejected = new Map(row.rejected.map((entry) => [entry.gametype, entry.reason]));
      const cells = pool.columns.map((name) => {
        const engine = engineFor(api, name);
        const ok = !supports || !engine || supports.has(engine);
        const why = rejected.get(name);
        return h('td', { class: 'h1u-tick' + (ok ? '' : ' h1u-no') + (why ? ' h1u-bad' : '') }, [h('input', { type: 'checkbox',
          checked: row.gametypes.has(name), disabled: !admin || (!ok && !row.gametypes.has(name)),
          title: why ? `Can't be played: ${why}` : ok ? (supports ? '' : 'This map hasn\'t been loaded on this server yet: not known') :
            `This map has no ${engine} spots`,
          listen: { change: (event) => {
            if (event.target.checked) row.gametypes.add(name); else row.gametypes.delete(name);
            changed(api);
          } } })]);
      });
      return h('tr', { class: row.gametypes.size ? '' : 'h1u-empty' }, [
        h('td', {}, [h('span', { text: item ? item.label : row.token }),
          hidden.length ? h('span', { class: 'note', text: ` also ${hidden.join(', ')}` }) : null]),
        h('td', {}, [h('span', { class: 'h1u-badge h1u-' + who, text: WHO[who] })])
      ].concat(cells).concat([h('td', {}, [admin ? h('button', { type: 'button', class: 'small', text: 'Remove',
        listen: { click: () => { pool.rows.splice(index, 1); changed(api); } } }) : null])]));
    });
    const table = h('table', { class: 'h1u-pool' }, [h('thead', {}, [head]), h('tbody', {}, body)]);

    // (adding a map: the maps not in the pool, by who can join them and a search)
    const inPool = new Set(pool.rows.map((row) => String(row.token).toLowerCase()));
    const text = pool.search.trim().toLowerCase();
    const choices = poolItems().filter((item) => !inPool.has(item.token.toLowerCase()) &&
      (pool.filter === 'all' || h1uWhoJoins(item.kind) === pool.filter) && (!text || item.search.includes(text)));
    const select = h('select', { id: 'h1u-pool-map', disabled: !admin }, choices.length ?
      choices.map((item) => api.option(item.token, `${item.label} — ${WHO[h1uWhoJoins(item.kind)]}`)) :
      [api.option('', 'No maps match', true, true)]);
    const filters = POOL_FILTERS.map(([key, label]) => h('button', { type: 'button', class: 'small' + (key === pool.filter ? ' h1u-on' : ''),
      text: label, listen: { click: () => { pool.filter = key; renderPool(api); } } }));
    const search = h('input', { type: 'search', placeholder: 'Search maps', value: pool.search, id: 'h1u-pool-search',
      listen: { input: (event) => { pool.search = event.target.value; renderPool(api); doc.getElementById('h1u-pool-search').focus(); } } });
    const add = h('button', { type: 'button', class: 'small', text: 'Add to the pool', disabled: !admin || !choices.length,
      listen: { click: () => {
        const token = doc.getElementById('h1u-pool-map').value;
        if (!token) return;
        pool.rows.push({ token, gametypes: new Set(), rejected: [] });
        changed(api);
      } } });

    const counts = { crossplay: 0, xbox: 0, pc: 0, missing: 0 };
    let games = 0;
    for (const row of pool.rows) {
      const item = itemOf(row.token);
      counts[item ? h1uWhoJoins(item.kind) : 'missing']++;
      games += row.gametypes.size;
    }
    const empty = pool.rows.filter((row) => !row.gametypes.size).length;
    const summary = `${pool.rows.length} map${pool.rows.length === 1 ? '' : 's'}, ${games} map and gametype pairs. ` +
      `${counts.crossplay} crossplay, ${counts.xbox} Xbox only, ${counts.pc} PC only.` +
      (counts.missing ? ` ${counts.missing} not on this server (remove ${counts.missing === 1 ? 'it' : 'them'} to save).` : '') +
      (empty ? ` ${empty} with no gametype ticked (left out when saved).` : '');

    const save = h('button', { type: 'button', class: 'primary', text: 'Save', disabled: !admin || !pool.dirty,
      listen: { click: () => savePool(api) } });
    const revert = h('button', { type: 'button', text: 'Revert', disabled: !pool.dirty, listen: { click: () => loadPool(api) } });
    const poolPanel = h('div', { class: 'panel wide' }, [
      h('h2', { text: 'Pool' }),
      h('div', { class: 'h1u-map-bar' }, [...filters, search]),
      h('div', { class: 'h1u-map-bar' }, [select, add]),
      h('div', { class: 'h1u-pool-scroll' }, [table]),
      h('p', { class: 'note', text: summary }),
      h('div', { class: 'bar' }, [save, revert])]);
    // (a tick or a Remove re-draws the tab: the grid and the page stay where they were scrolled, not back at the top)
    const before = section.querySelector('.h1u-pool-scroll');
    const kept = before ? [before.scrollTop, before.scrollLeft] : null;
    const pageX = root.scrollX, pageY = root.scrollY;
    section.replaceChildren(h('div', { class: 'grid' }, [modePanel, columnsPanel, poolPanel]));
    const after = section.querySelector('.h1u-pool-scroll');
    if (kept && after) { after.scrollTop = kept[0]; after.scrollLeft = kept[1]; }
    if (root.scrollX !== pageX || root.scrollY !== pageY) root.scrollTo(pageX, pageY);
  }

  async function savePool(api) {
    const result = await api.call('PUT', '/api/pool', h1uPoolBody(pool.playlist, pool.recent, pool.columns, pool.rows));
    if (result.ok) {
      takePool(api, result.data);
      renderPool(api);
      api.toast('The playlist is saved.');
      return;
    }
    const rejected = result.error && Array.isArray(result.error.rejected) ? result.error.rejected : [];
    api.toast(rejected.length ? 'Not saved: ' + rejected.map((entry) => (entry.map ? `${entry.map} ${entry.gametype}: ` : '') +
      entry.reason).join('; ') : 'Not saved: ' + ((result.error && result.error.message) || 'the server said no'), true);
  }

  // ---------- the Bots panel (Status tab, admins: /api/settings' server.bots, _difficulty, _even_teams)

  const bots = { shown: false, settings: {} };

  function botsPanel(api) {
    if (!api.admin || bots.shown) return;
    const grid = doc.querySelector('#tab-status .grid');
    if (!grid) return;
    bots.shown = true;
    const mode = api.h('select', { id: 'h1u-bots-mode' }, H1U_BOT_MODES.map(([value, text]) => api.option(value, text)));
    const count = api.h('input', { type: 'number', id: 'h1u-bots-count', min: 1, max: 16, step: '1', value: '8',
      attrs: { 'aria-label': 'How many' } });
    const unit = api.h('span', { id: 'h1u-bots-unit', class: 'note' });
    const difficulty = api.h('select', { id: 'h1u-bots-difficulty' },
      [['easy', 'Easy'], ['normal', 'Normal'], ['heroic', 'Heroic'], ['legendary', 'Legendary']].map(([value, text]) => api.option(value, text)));
    const even = api.h('input', { type: 'checkbox', id: 'h1u-bots-even' });
    const save = api.h('button', { type: 'submit', id: 'h1u-bots-save', text: 'Save' });
    const note = api.h('p', { class: 'note', id: 'h1u-bots-note' });
    const shown = () => {
      count.hidden = !(mode.value === 'fill' || mode.value === 'count');
      unit.textContent = mode.value === 'fill' ? 'players' : mode.value === 'count' ? 'bots' : '';
    };
    mode.addEventListener('change', shown);
    const form = api.h('form', { id: 'h1u-bots-form', class: 'h1u-bots' }, [
      api.h('div', { class: 'inline' }, [mode, count, unit]),
      api.h('label', { htmlFor: 'h1u-bots-difficulty', text: 'Difficulty ' }), difficulty,
      api.h('label', { class: 'check' }, [even, ' Even teams: a bot more when a team game has an odd number of players']),
      api.h('div', { class: 'bar' }, [save]), note]);
    form.addEventListener('submit', async (event) => {
      event.preventDefault();
      const most = Number((bots.settings['server.max_players'] || {}).value) || 16;
      const text = h1uBotsText(mode.value, count.value, Math.min(16, most));
      if (text === null) {
        note.textContent = mode.value === 'count' ? 'Bots: 1 to 15.' : `Players: 1 to ${Math.min(16, most)}.`;
        return;
      }
      const body = {};
      const put = (name, value) => { if (bots.settings[name] && !bots.settings[name].pinned) body[name] = value; };
      put('server.bots', text);
      put('server.bots_difficulty', difficulty.value);
      put('server.bots_even_teams', even.checked);
      const result = await api.call('PUT', '/api/settings', body);
      const refused = result.ok ? (result.data.errors || []) : [];
      note.textContent = !result.ok ? 'Not saved: the server said no.' : refused.length ?
        `Refused: ${refused.map((error) => error.name).join(', ')}.` : 'Saved: the bots change within a few seconds.';
      loadBots(api);
    });
    const panel = api.h('div', { class: 'panel', id: 'h1u-bots' }, [api.h('h2', { text: 'Bots' }), form]);
    grid.insertBefore(panel, grid.children[2] || null);
    shown();
    loadBots(api);
  }

  async function loadBots(api) {
    const result = await api.call('GET', '/api/settings');
    if (!result.ok) return;
    const list = Array.isArray(result.data.settings) ? result.data.settings : [];
    bots.settings = Object.fromEntries(list.map((setting) => [setting.name, setting]));
    const get = (name) => bots.settings[name] || {};
    const parsed = h1uBotsParse(get('server.bots').value);
    $('h1u-bots-mode').value = parsed.mode;
    $('h1u-bots-count').value = String(parsed.count);
    $('h1u-bots-difficulty').value = String(get('server.bots_difficulty').value || 'normal').toLowerCase().replace('hard', 'heroic');
    const even = get('server.bots_even_teams').value;
    $('h1u-bots-even').checked = even === true || /^(true|1|on|yes)$/i.test(String(even));
    $('h1u-bots-mode').dispatchEvent(new root.Event('change'));
    const pinned = ['server.bots', 'server.bots_difficulty', 'server.bots_even_teams'].filter((name) => get(name).pinned);
    const missing = !bots.settings['server.bots'];
    for (const id of ['h1u-bots-mode', 'h1u-bots-count']) $(id).disabled = missing || !!get('server.bots').pinned;
    $('h1u-bots-difficulty').disabled = missing || !!get('server.bots_difficulty').pinned;
    $('h1u-bots-even').disabled = !bots.settings['server.bots_even_teams'] || !!get('server.bots_even_teams').pinned;
    $('h1u-bots-save').disabled = missing;
    if (missing) $('h1u-bots-note').textContent = 'This server build has no bot settings to change.';
    else if (pinned.length) $('h1u-bots-note').textContent = 'Set by the server\'s launch (' +
      pinned.map((name) => get(name).env).join(', ') + '): take it out of the launch command to change it here.';
  }

  return {
    // app.js's showTab('playlist'): the pool read (again, unless there are changes not saved)
    playlist(api) {
      state.api = api;
      if (!state.items.length) state.items = h1uMapItems(api.page.maps, api.mapToken, api.titleOf);
      if (pool.loaded && pool.dirty) renderPool(api);
      else loadPool(api);
    },
    // app.js's renderGametypeForm: the gametype editor's form (h1uGametypeModel), drawn again at each change; a change
    // writes the file's text (api.setTomlValue keeps its other lines, comments and order) and the text's typing draws
    // it again (app.js)
    gametypeForm(api) {
      const h = api.h;
      const form = api.form;
      const editor = form.closest('.editor');
      if (editor) editor.classList.add('h1u-editor');
      const parsed = api.parseToml(api.text());
      const top = parsed.values[''] || {};
      const gametypes = api.page.gametypes || {};
      const names = api.builtinNames(gametypes.builtin);
      const base = top.base;
      const engine = api.engineOf(base, gametypes.builtin);
      const fields = api.gametypeFields(gametypes.schema, base, gametypes.builtin);
      const model = h1uGametypeModel(fields, (gametypes.builtin_values || {})[base], parsed, engine);
      const disabled = !api.admin;
      const write = (table, key, value) => {
        api.setText(api.setTomlValue(api.text(), table, key, value));
        api.rerender();
      };

      // the head: the base (by game engine) and the name the lobby shows
      const byEngine = new Map();
      for (const name of names) {
        const group = api.engineOf(name, gametypes.builtin) || 'other';
        if (!byEngine.has(group)) byEngine.set(group, []);
        byEngine.get(group).push(name);
      }
      const baseSelect = h('select', { id: 'h1u-gt-base', disabled, listen: { change: (event) => write('', 'base', event.target.value) } },
        [...(names.includes(base) ? [] : [api.option(base || '', base ? `${base} (no such built-in)` : 'Choose one', true)]),
          ...[...byEngine.entries()].map(([group, list]) => h('optgroup', { attrs: { label: h1uGametypeTitle(group) } },
            list.map((name) => api.option(name, h1uGametypeTitle(name), name === base))))]);
      const nameInput = h('input', { id: 'h1u-gt-name', value: top.name || '', maxLength: 11, disabled,
        placeholder: h1uGametypeTitle(base), listen: { change: (event) => write('', 'name', event.target.value.trim() || undefined) } });
      const head = h('div', { class: 'h1u-gt-head' }, [
        h('label', { htmlFor: 'h1u-gt-base' }, [h('span', { text: 'Based on' }), baseSelect]),
        h('label', { htmlFor: 'h1u-gt-name' }, [h('span', { text: 'Name in the lobby (11 letters)' }), nameInput])]);

      const only = h('input', { type: 'checkbox', id: 'h1u-gt-only', checked: !!state.gametypeChangedOnly,
        listen: { change: (event) => { state.gametypeChangedOnly = event.target.checked; api.rerender(); } } });
      const summary = h('div', { class: 'h1u-gt-summary' }, [
        h('span', { text: model.changed ? `${model.changed} setting${model.changed === 1 ? '' : 's'} differ from ${h1uGametypeTitle(base)}; ` +
          'the rest play as its defaults.' : `Every setting plays as ${h1uGametypeTitle(base)}'s default.` }),
        h('label', { class: 'h1u-choice', htmlFor: 'h1u-gt-only' }, [only, 'Show only what differs'])]);

      // a row: its label, its control (the first choice: the default, the base's value), a button back to the default,
      // and a line under it (why it's greyed, else what it does)
      const rowNode = (row) => {
        const id = `h1u-gt-${row.key}`;
        const table = row.field.table;
        let control;
        if (row.kind === 'number') {
          const input = h('input', { type: 'number', id, step: '1', min: row.field.min, max: row.field.max, disabled,
            value: row.set ? String(row.value) : '', placeholder: h1uPlaceholder(row, row.baseValue),
            listen: { change: (event) => {
              const text = event.target.value.trim();
              write(table, row.fileKey, text === '' ? undefined : Number(text));
            } } });
          control = h('span', { class: 'h1u-num' }, [input, row.unit ? h('span', { class: 'h1u-unit', text: row.unit }) : null]);
        } else {
          control = h('select', { id, disabled, listen: { change: (event) => {
            const index = event.target.selectedIndex - 1;
            write(table, row.fileKey, index < 0 ? undefined : row.options[index][0]);
          } } }, [api.option('', `Default (${h1uValueText(row, row.baseValue)})`, !row.set),
            ...row.options.map(([value, label]) => api.option(String(value), label, row.set && row.value === value))]);
        }
        const reset = row.set && !disabled ? h('button', { type: 'button', class: 'small h1u-reset',
          title: `Back to ${h1uGametypeTitle(base)}'s ${h1uValueText(row, row.baseValue)}`, text: 'Use default',
          listen: { click: () => write(table, row.fileKey, undefined) } }) : null;
        const bad = row.kind === 'number' && row.set && (typeof row.value !== 'number' ||
          (row.field.min != null && row.value < row.field.min) || (row.field.max != null && row.value > row.field.max));
        const note = bad ? `${row.field.min} to ${row.field.max}` : row.off || row.help;
        return h('div', { class: `h1u-row${row.set ? ' h1u-set' : ''}${row.off ? ' h1u-off' : ''}${bad ? ' h1u-bad' : ''}` }, [
          h('label', { class: 'h1u-label', htmlFor: id, text: row.label }), control,
          note || reset ? h('div', { class: 'h1u-foot' }, [h('p', { class: 'h1u-hint', text: note || '' }), reset]) : null]);
      };
      const sections = model.sections.map((section) => {
        const rows = section.rows.filter((row) => !state.gametypeChangedOnly || row.set);
        if (!rows.length) return null;
        return h('fieldset', { class: 'h1u-gt-section' }, [h('legend', { text: section.title }), ...rows.map(rowNode)]);
      }).filter(Boolean);
      const parts = [head, summary];
      if (!engine && base) parts.push(h('p', { class: 'error', text: `${base} isn't a built-in gametype: choose one above.` }));
      if (model.unknown.length) {
        parts.push(h('p', { class: 'note', text: `The file also says ${model.unknown.join(', ')}: this editor doesn't know ` +
          'those lines; the server refuses a rule it doesn\'t know.' }));
      }
      parts.push(sections.length ? h('div', { class: 'h1u-gt-sections' }, sections) :
        h('p', { class: 'note', text: 'Nothing differs from the base yet.' }));
      form.replaceChildren(...parts);
    },
    // app.js's renderPickers: the map list and the gametypes
    pickers(api) {
      state.api = api;
      botsPanel(api);
      state.items = h1uMapItems(api.page.maps, api.mapToken, api.titleOf);
      ensureBar();
      fillMaps();
      // (the Playlist tab open before the maps and gametypes came: drawn again with them)
      const section = doc.getElementById('tab-playlist');
      if (section && !section.hidden) {
        if (pool.loaded) {
          if (!pool.columns.length) pool.columns = defaultColumns(api);
          renderPool(api);
        } else loadPool(api);
      }
    },
    // app.js's renderRotation: an Edit button on each slot (admins)
    rotation(api) {
      state.api = api;
      if (!api.admin) return;
      const rows = doc.querySelectorAll('#rotation li');
      rows.forEach((row, index) => {
        const actions = row.querySelector('.actions');
        if (!actions || actions.querySelector('.h1u-edit')) return;
        actions.insertBefore(api.h('button', { type: 'button', class: 'small h1u-edit', text: 'Edit',
          listen: { click: () => startEditing(index) } }), actions.firstChild);
        row.classList.toggle('h1u-editing', index === state.editing);
      });
      if (state.editing !== null && state.editing >= api.page.rotation.entries.length) stopEditing();
    },
  };
}

if (typeof module !== 'undefined' && module.exports) {
  module.exports = { h1uGametypesIn, h1uMapItems, h1uFilterItems, h1uWhoJoins, h1uSupports, h1uPoolBody, h1uBotsParse,
    h1uBotsText, h1uGametypeTitle, h1uChoiceLabel, h1uValueText, h1uGametypeModel };
} else {
  window.h1uServerUi = h1uServerUi(window);
}
