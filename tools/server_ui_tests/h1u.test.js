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
