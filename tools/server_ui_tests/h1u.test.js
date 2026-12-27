// Halo 1 Unlimited's additions to the page (port/assets/server_ui/h1u.js): the rotation's map list and gametypes

'use strict';

const test = require('node:test');
const assert = require('node:assert');
const { h1uGametypesIn, h1uMapItems, h1uFilterItems, h1uWhoJoins, h1uSupports, h1uPoolBody } =
  require('../../port/assets/server_ui/h1u.js');
const { mapToken, titleOf } = require('../../port/assets/server_ui/app.js');

const maps = [
  { name: '+CustomEd/Anxiety', kind: 'folder', title: 'Anxiety', gametypes: 'Slayer, CTF', link: 'custom_maps\\anxiety' },
  { name: 'anxiety', kind: 'custom', title: 'anxiety' },
  { name: '+Lone/Thing', kind: 'folder', title: 'Thing', link: 'custom_maps\\missing' },
  { name: '+PackA/Bigass', kind: 'folder', title: 'Bigass Day' },
  { name: '+PackB/Bigass', kind: 'folder', title: 'Bigass Day', gametypes: 'King of the Hill' },
  { name: 'beavercreek', kind: 'xbox', title: 'Battle Creek' },
  { name: 'hugeass', kind: 'custom', title: 'Hugeass' },
];

test('a "Gametypes:" line', () => {
  assert.deepStrictEqual([...h1uGametypesIn('Slayer, CTF, King of the Hill')].sort(), ['ctf', 'king', 'slayer']);
  assert.strictEqual(h1uGametypesIn(''), null);
  assert.strictEqual(h1uGametypesIn(undefined), null);
});

test('a linked pair is one entry, under the folder map\'s title, adding the Custom Edition map', () => {
  const items = h1uMapItems(maps, mapToken, titleOf);
  const linked = items.filter((item) => item.kind === 'linked');
  assert.strictEqual(linked.length, 1);
  assert.strictEqual(linked[0].token, 'custom_maps\\anxiety');
  assert.strictEqual(linked[0].label, 'Anxiety (linked)');
  assert.ok(!items.some((item) => item.kind === 'custom' && item.token === 'custom_maps\\anxiety'));
  // (a link to a Custom Edition map the server hasn't: the folder map alone)
  assert.ok(items.some((item) => item.kind === 'folder' && item.token === '+Lone/Thing'));
});

test('copies of one title say where they are; filters and search', () => {
  const items = h1uMapItems(maps, mapToken, titleOf);
  assert.deepStrictEqual(items.filter((item) => item.label.startsWith('Bigass')).map((item) => item.label),
    ['Bigass Day (folder map: PackA/Bigass)', 'Bigass Day (folder map: PackB/Bigass)']);
  assert.strictEqual(h1uFilterItems(items, 'stock', '').length, 1);
  assert.strictEqual(h1uFilterItems(items, 'all', 'bigass').length, 2);
  assert.ok(h1uFilterItems(items, 'stock', '')[0].gametypes.has('race'));
});

test("the pool's rows: who can join, and what a map takes", () => {
  const items = h1uMapItems(maps, mapToken, titleOf);
  const kindOf = (token) => items.find((item) => item.token === token).kind;
  assert.strictEqual(h1uWhoJoins(kindOf('custom_maps\\anxiety')), 'crossplay');
  assert.strictEqual(h1uWhoJoins(kindOf('beavercreek')), 'crossplay');
  assert.strictEqual(h1uWhoJoins(kindOf('+PackA/Bigass')), 'xbox');
  assert.strictEqual(h1uWhoJoins(kindOf('custom_maps\\hugeass')), 'pc');
  // (the server's own look at the map wins over info.txt; a linked pair's bits on either half count)
  const seen = maps.map((map) => (map.name === '+CustomEd/Anxiety' ? { ...map, supports: 2 | 8 } : map));
  const anxiety = items.find((item) => item.token === 'custom_maps\\anxiety');
  assert.deepStrictEqual([...h1uSupports(anxiety, seen)].sort(), ['king', 'slayer']);
  assert.deepStrictEqual([...h1uSupports(anxiety, maps)].sort(), ['ctf', 'slayer']);
  assert.strictEqual(h1uSupports(items.find((item) => item.token === 'custom_maps\\hugeass'), maps), null);
});

test("the pool's save: rows with no gametype ticked left out", () => {
  const body = h1uPoolBody('pool', 40, ['slayer', 'ctf'], [{ token: 'bloodgulch', gametypes: new Set(['ctf', 'slayer']) },
    { token: '+PackA/Bigass', gametypes: new Set() }]);
  assert.deepStrictEqual(body, { playlist: 'pool', recent: 16, columns: ['slayer', 'ctf'],
    maps: [{ map: 'bloodgulch', gametypes: ['ctf', 'slayer'] }] });
});

const { h1uBotsParse, h1uBotsText } = require('../../port/assets/server_ui/h1u.js');

test('server.bots as the Bots panel shows it, and back', () => {
  assert.deepStrictEqual(h1uBotsParse('fill 8'), { mode: 'fill', count: 8 });
  assert.deepStrictEqual(h1uBotsParse('Fill to 12'), { mode: 'fill', count: 12 });
  assert.deepStrictEqual(h1uBotsParse('5'), { mode: 'count', count: 5 });
  assert.deepStrictEqual(h1uBotsParse('suggested'), { mode: 'suggested', count: 8 });
  assert.deepStrictEqual(h1uBotsParse('off'), { mode: 'off', count: 8 });
  assert.deepStrictEqual(h1uBotsParse(''), { mode: 'off', count: 8 });
  assert.deepStrictEqual(h1uBotsParse('fill'), { mode: 'off', count: 8 });
  assert.strictEqual(h1uBotsText('fill', '8'), 'fill 8');
  assert.strictEqual(h1uBotsText('count', 4), '4');
  assert.strictEqual(h1uBotsText('count', 16), null);
  assert.strictEqual(h1uBotsText('fill', 16), 'fill 16');
  assert.strictEqual(h1uBotsText('fill', 12, 10), null);
  assert.strictEqual(h1uBotsText('fill', 'x'), null);
  assert.strictEqual(h1uBotsText('max', ''), 'max');
});

// ---------- the gametype editor's model (h1u.js h1uGametypeModel)

const { h1uGametypeModel, h1uChoiceLabel, h1uValueText, h1uGametypeTitle } = require('../../port/assets/server_ui/h1u.js');
const { parseToml, gametypeFields } = require('../../port/assets/server_ui/app.js');

const gtSchema = { fields: [
  { key: 'teams', table: 'universal', engine: 'all', type: 'boolean', description: 'Teams' },
  { key: 'score_to_win', alias: 'score', table: 'universal', engine: 'all', type: 'integer', min: 0, max: 999, description: 'Score' },
  { key: 'no_shields', table: 'universal', engine: 'all', type: 'boolean', description: 'Players have no shields' },
  { key: 'vehicle_set', alias: 'vehicles', table: 'universal', engine: 'all', type: 'choice',
    choices: ['default', 'none', 'warthog', 'ghost', 'scorpion'], description: 'The vehicles on the map' },
  { key: 'team_vehicles', table: 'options', engine: 'all', type: 'choice', choices: ['gametype', 'pc', 'custom'], description: 'x' },
  { key: 'light_vehicles', table: 'options', engine: 'all', type: 'choice', choices: ['all', 'none', '1', '2'], description: 'x' },
  { key: 'warthogs', table: 'options', engine: 'all', type: 'integer', min: 0, max: 4, description: 'x' },
  { key: 'auto_team_balance', table: 'options', engine: 'all', type: 'boolean', description: 'x' },
  { key: 'ball_type', table: 'oddball', engine: 'oddball', type: 'integer', min: 0, max: 2, description: 'x' },
  { key: 'new_rule', table: 'options', engine: 'all', type: 'boolean', description: 'A rule this editor has no row for' },
] };
const gtBase = { teams: true, score_to_win: 50, no_shields: false, vehicle_set: 'warthog', team_vehicles: 'gametype',
  light_vehicles: 'all', warthogs: 0, auto_team_balance: true, new_rule: false };
const gtRows = (model) => Object.fromEntries(model.sections.flatMap((section) => section.rows).map((row) => [row.key, row]));
const gtModel = (text, base = gtBase, engine = 'slayer') =>
  h1uGametypeModel(gametypeFields(gtSchema, 'team_slayer', []), base, parseToml(text), engine);

test('the editor: a file that sets nothing plays as its base, the vehicle set\'s fields on', () => {
  const model = gtModel('base = "team_slayer"\n');
  const rows = gtRows(model);
  assert.strictEqual(model.changed, 0);
  assert.deepStrictEqual(model.unknown, []);
  assert.strictEqual(rows.vehicle_set.set, false);
  assert.strictEqual(h1uValueText(rows.vehicle_set, rows.vehicle_set.baseValue), 'Warthogs');
  assert.strictEqual(rows.vehicle_set.off, null);
  assert.ok(rows.warthogs.off, 'counts greyed without custom vehicles');
  assert.ok(!rows.ball_type, 'another engine\'s field left out');
  assert.ok(model.sections.some((section) => section.title === 'Other' && section.rows[0].key === 'new_rule'));
});

test('the editor: Halo\'s ALL is "default", and custom vehicles grey the set and light up the counts', () => {
  let rows = gtRows(gtModel('base = "team_slayer"\n[universal]\nvehicle_set = "default"\n'));
  assert.strictEqual(rows.vehicle_set.set, true);
  assert.strictEqual(h1uValueText(rows.vehicle_set, rows.vehicle_set.value), 'All');
  rows = gtRows(gtModel('base = "team_slayer"\n[options]\nteam_vehicles = "custom"\n'));
  assert.ok(rows.vehicle_set.off && rows.light_vehicles.off);
  assert.strictEqual(rows.warthogs.off, null);
  // (the server's rule: a count given without team_vehicles makes them custom)
  rows = gtRows(gtModel('base = "team_slayer"\n[options]\nwarthogs = 2\n'));
  assert.strictEqual(rows.team_vehicles.playing, 'custom');
  assert.strictEqual(rows.warthogs.off, null);
  assert.ok(rows.vehicle_set.off);
});

test('the editor: no_ switches shown the right way round, aliases read, teams-only rows greyed', () => {
  const model = gtModel('base = "slayer"\n[universal]\nno_shields = true\nscore = 25\nteams = false\n');
  const rows = gtRows(model);
  assert.strictEqual(h1uValueText(rows.no_shields, rows.no_shields.value), 'Off');
  assert.strictEqual(rows.no_shields.label, 'Shields');
  assert.strictEqual(rows.score_to_win.value, 25);
  assert.strictEqual(rows.score_to_win.fileKey, 'score');
  assert.ok(rows.auto_team_balance.off);
  assert.strictEqual(model.changed, 3);
});

test('the editor: lines it doesn\'t know are listed, CTF always has teams, oddball\'s numbers named', () => {
  let model = gtModel('base = "team_slayer"\n[options]\nspeed = 3\n');
  assert.deepStrictEqual(model.unknown, ['[options] speed']);
  const fields = gametypeFields(gtSchema, 'oddball', []);
  model = h1uGametypeModel(fields, { ...gtBase, ball_type: 2 }, parseToml('base = "oddball"\n'), 'oddball');
  const rows = gtRows(model);
  assert.strictEqual(rows.ball_type.kind, 'named');
  assert.deepStrictEqual(rows.ball_type.options.map((option) => option[1]), ['Normal', 'Reverse tag', 'Juggernaut']);
  assert.strictEqual(h1uValueText(rows.ball_type, rows.ball_type.baseValue), 'Juggernaut');
  model = h1uGametypeModel(gametypeFields(gtSchema, 'ctf', []), gtBase, parseToml('base = "ctf"\n'), 'ctf');
  assert.ok(gtRows(model).teams.off);
  assert.strictEqual(h1uChoiceLabel('light_vehicles', '2'), '2 a team');
  assert.strictEqual(h1uChoiceLabel('spawn_grenades', 'up_to_16'), 'Only up to 16 players');
  assert.strictEqual(h1uGametypeTitle('team_oddball'), 'Team Ball');
  assert.strictEqual(h1uGametypeTitle('elimination'), 'Elimination');
});

test('a campaign level: by its path (or folder key), co-op only, not in the pool', () => {
  const list = maps.concat([
    { name: 'b30', level: 'levels\\b30\\b30', kind: 'campaign', title: 'The Silent Cartographer' },
    { name: '+Pack/Level 1', level: '+Pack/Level 1', kind: 'campaign', title: 'Level One' },
  ]);
  const items = h1uMapItems(list, mapToken, titleOf);
  const b30 = items.find((item) => item.kind === 'campaign' && item.token === 'levels\\b30\\b30');
  assert.ok(b30);
  assert.strictEqual(b30.label, 'The Silent Cartographer (campaign)');
  assert.deepStrictEqual([...b30.gametypes], ['coop']);
  assert.ok(items.some((item) => item.kind === 'campaign' && item.token === '+Pack/Level 1'));
  assert.ok(!items.some((item) => item.kind === 'stock' && item.token === 'b30'));
  assert.strictEqual(h1uFilterItems(items, 'campaign', '').length, 2);
});
