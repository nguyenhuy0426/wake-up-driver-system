// aosp/device/brcm/rpi4/dms/app/tests/nav.test.js
//
// Chạy: node --test aosp/device/brcm/rpi4/dms/app/tests/
//
// nav.js là phần thuần logic của trang bản đồ (định dạng, câu chỉ đường,
// chiếu vị trí lên lộ trình). Nó không đụng DOM nên chạy được dưới node,
// và mọi con số tài xế nhìn thấy trên băng chỉ đường đều đi qua đây.
'use strict';

const test = require('node:test');
const assert = require('node:assert/strict');
const nav = require('../assets/nav.js');

// ------------------------------------------------------------ Định dạng

test('distance under 100 m rounds to 10 m', () => {
  assert.equal(nav.formatDistance(47), '50 m');
  assert.equal(nav.formatDistance(3), '0 m');
});

test('distance under 1 km rounds to 50 m', () => {
  assert.equal(nav.formatDistance(312), '300 m');
  assert.equal(nav.formatDistance(980), '1 km');
});

test('distance in km uses a Vietnamese decimal comma', () => {
  assert.equal(nav.formatDistance(1234), '1,2 km');
  assert.equal(nav.formatDistance(2000), '2 km');
});

test('long distances drop the decimal', () => {
  assert.equal(nav.formatDistance(15400), '15 km');
});

test('duration never shows zero minutes for a real trip', () => {
  assert.equal(nav.formatDuration(20), '1 phút');
  assert.equal(nav.formatDuration(725), '12 phút');
});

test('duration over an hour shows hours and minutes', () => {
  assert.equal(nav.formatDuration(3900), '1 giờ 5 phút');
  assert.equal(nav.formatDuration(7200), '2 giờ');
});

test('clock is zero padded 24h', () => {
  assert.equal(nav.formatClock(new Date(2026, 9, 8, 9, 5)), '09:05');
});

// ---------------------------------------------------------- Câu chỉ đường

function step(type, modifier, name, extra) {
  return Object.assign({ name: name || '', maneuver: { type, modifier } }, extra || {});
}

test('turns name the street when OSRM gives one', () => {
  assert.equal(nav.instruction(step('turn', 'left', 'Phố Huế')), 'Rẽ trái vào Phố Huế');
  assert.equal(nav.instruction(step('turn', 'right', '')), 'Rẽ phải');
});

test('slight and sharp turns are distinguished', () => {
  assert.equal(nav.instruction(step('turn', 'slight right', 'Láng')), 'Chếch sang phải vào Láng');
  assert.equal(nav.instruction(step('turn', 'sharp left', '')), 'Rẽ gắt sang trái');
});

test('u-turn has its own wording', () => {
  assert.equal(nav.instruction(step('turn', 'uturn', '')), 'Quay đầu');
});

test('roundabout tells which exit', () => {
  const s = step('roundabout', 'right', 'Kim Mã', { maneuver: { type: 'roundabout', modifier: 'right', exit: 2 } });
  assert.equal(nav.instruction(s), 'Vào vòng xuyến, đi lối ra thứ 2 vào Kim Mã');
});

test('arrival mentions the side of the road', () => {
  assert.equal(nav.instruction(step('arrive', 'left', '')), 'Đã đến nơi, điểm đến ở bên trái');
  assert.equal(nav.instruction(step('arrive', undefined, '')), 'Đã đến nơi');
});

test('depart and continue read naturally', () => {
  assert.equal(nav.instruction(step('depart', 'right', 'Trần Duy Hưng')), 'Xuất phát trên Trần Duy Hưng');
  assert.equal(nav.instruction(step('continue', 'straight', 'Giải Phóng')), 'Đi thẳng trên Giải Phóng');
  assert.equal(nav.instruction(step('new name', 'straight', 'Nguyễn Trãi')), 'Đi tiếp vào Nguyễn Trãi');
});

test('forks and ramps', () => {
  assert.equal(nav.instruction(step('fork', 'slight left', '')), 'Đi theo nhánh bên trái');
  assert.equal(nav.instruction(step('off ramp', 'right', '')), 'Rời đường chính bên phải');
  assert.equal(nav.instruction(step('end of road', 'left', 'Lê Duẩn')), 'Cuối đường, rẽ trái vào Lê Duẩn');
});

test('unknown maneuver falls back to the modifier, never to raw OSRM text', () => {
  assert.equal(nav.instruction(step('weird', 'left', '')), 'Rẽ trái');
  assert.equal(nav.instruction(step('weird', undefined, '')), 'Đi tiếp');
});

test('icon keys follow the modifier', () => {
  assert.equal(nav.iconKey(step('turn', 'sharp right')), 'sharp-right');
  assert.equal(nav.iconKey(step('roundabout', 'left')), 'roundabout');
  assert.equal(nav.iconKey(step('arrive', 'left')), 'arrive');
  assert.equal(nav.iconKey(step('continue', 'straight')), 'straight');
});

// ------------------------------------------------------------ Lộ trình

// Một chữ L: 0,0 → 0,0.01 (đi đông ~1,1 km) → 0.01,0.01 (đi bắc ~1,1 km).
// OSRM trả toạ độ [lon, lat].
const osrmL = {
  distance: 2224, duration: 300,
  legs: [{ steps: [
    { name: 'A', distance: 1112, duration: 150,
      maneuver: { type: 'depart', modifier: 'right', location: [0, 0] },
      geometry: { coordinates: [[0, 0], [0.005, 0], [0.01, 0]] } },
    { name: 'B', distance: 1112, duration: 150,
      maneuver: { type: 'turn', modifier: 'left', location: [0.01, 0] },
      geometry: { coordinates: [[0.01, 0], [0.01, 0.01]] } },
    { name: '', distance: 0, duration: 0,
      maneuver: { type: 'arrive', location: [0.01, 0.01] },
      geometry: { coordinates: [[0.01, 0.01], [0.01, 0.01]] } },
  ] }],
};

test('buildRoute flattens steps into one lat/lon line without duplicate joints', () => {
  const r = nav.buildRoute(osrmL);
  assert.deepEqual(r.coords[0], [0, 0]);
  assert.deepEqual(r.coords[r.coords.length - 1], [0.01, 0.01]);
  assert.equal(r.coords.length, 4);
  assert.equal(r.steps.length, 3);
  assert.equal(r.steps[1].start, r.cum[2]);
});

test('haversine of 0.01 degree at the equator is about 1.11 km', () => {
  const d = nav.haversine([0, 0], [0, 0.01]);
  assert.ok(Math.abs(d - 1112) < 3, String(d));
});

test('locate projects a point beside the road onto it', () => {
  const r = nav.buildRoute(osrmL);
  const at = nav.locate(r, [0.0002, 0.005]);   // ~22 m north of the first leg
  assert.ok(Math.abs(at.along - 556) < 5, String(at.along));
  assert.ok(Math.abs(at.offRoute - 22) < 2, String(at.offRoute));
});

test('progress reports the next maneuver and the distance to it', () => {
  const r = nav.buildRoute(osrmL);
  const p = nav.progress(r, 556);
  assert.equal(p.next.instruction, 'Rẽ trái vào B');
  assert.ok(Math.abs(p.toNext - 556) < 5, String(p.toNext));
  assert.ok(Math.abs(p.remaining - 1668) < 5, String(p.remaining));
  assert.ok(Math.abs(p.remainingSeconds - 225) < 2, String(p.remainingSeconds));
});

test('after the last turn the next maneuver is the arrival', () => {
  const r = nav.buildRoute(osrmL);
  const p = nav.progress(r, 1500);
  assert.equal(p.next.icon, 'arrive');
  assert.equal(p.arrived, false);
});

test('progress at the end of the line means arrived', () => {
  const r = nav.buildRoute(osrmL);
  assert.equal(nav.progress(r, r.total - 5).arrived, true);
});

test('pointAt walks along the line for the simulator', () => {
  const r = nav.buildRoute(osrmL);
  const p = nav.pointAt(r, 1112 + 556);
  assert.ok(Math.abs(p[0] - 0.005) < 1e-4 && Math.abs(p[1] - 0.01) < 1e-4, String(p));
  assert.deepEqual(nav.pointAt(r, 1e9), [0.01, 0.01]);
});

test('bearing follows the segment under the position', () => {
  const r = nav.buildRoute(osrmL);
  assert.ok(Math.abs(nav.bearingAt(r, 100) - 90) < 1);
  assert.ok(Math.abs(nav.bearingAt(r, 1500) - 0) < 1);
});
