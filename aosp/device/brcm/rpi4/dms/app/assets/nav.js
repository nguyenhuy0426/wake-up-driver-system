// aosp/device/brcm/rpi4/dms/app/assets/nav.js
//
// Phần thuần logic của chỉ đường: định dạng số, câu chỉ đường tiếng Việt từ
// bước OSRM, và chiếu vị trí xe lên lộ trình. Không đụng DOM, không gọi mạng,
// nên chạy được cả trong WebView (window.DmsNav) lẫn dưới node để test
// (tests/nav.test.js).
//
// Toạ độ bên trong luôn là [lat, lon] như Leaflet. OSRM trả [lon, lat]; chỉ
// buildRoute() được phép đổi chiều, một chỗ duy nhất.
(function (root, factory) {
  var api = factory();
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.DmsNav = api;
})(this, function () {
  'use strict';

  var EARTH_M = 6371008.8;
  var DEG = Math.PI / 180;
  /** Còn cách đích chừng này mét thì coi như đã tới — GPS xe sai ±10 m. */
  var ARRIVE_M = 15;

  // ---------------------------------------------------------- Định dạng

  function decimalComma(x) {
    return String(x).replace('.', ',');
  }

  function formatDistance(m) {
    var r;
    if (m < 100) {
      r = Math.round(m / 10) * 10;
    } else if (m < 1000) {
      r = Math.round(m / 50) * 50;
    } else {
      r = m;
    }
    if (r < 1000) return r + ' m';
    var km = r / 1000;
    if (km >= 10) return Math.round(km) + ' km';
    return decimalComma(Math.round(km * 10) / 10) + ' km';
  }

  function formatDuration(seconds) {
    var min = Math.max(1, Math.round(seconds / 60));
    if (min < 60) return min + ' phút';
    var h = Math.floor(min / 60);
    var rest = min % 60;
    return rest ? h + ' giờ ' + rest + ' phút' : h + ' giờ';
  }

  function pad2(n) {
    return n < 10 ? '0' + n : String(n);
  }

  function formatClock(date) {
    return pad2(date.getHours()) + ':' + pad2(date.getMinutes());
  }

  // ------------------------------------------------------ Câu chỉ đường

  var TURN = {
    'left': 'Rẽ trái',
    'right': 'Rẽ phải',
    'slight left': 'Chếch sang trái',
    'slight right': 'Chếch sang phải',
    'sharp left': 'Rẽ gắt sang trái',
    'sharp right': 'Rẽ gắt sang phải',
    'uturn': 'Quay đầu',
    'straight': 'Đi thẳng'
  };

  function sideOf(modifier) {
    if (/left/.test(modifier || '')) return 'trái';
    if (/right/.test(modifier || '')) return 'phải';
    return null;
  }

  function onto(name) {
    return name ? ' vào ' + name : '';
  }

  function lowerFirst(s) {
    return s.charAt(0).toLowerCase() + s.slice(1);
  }

  function streetOf(step) {
    return step.name || step.ref || '';
  }

  /** Câu chỉ đường cho MỘT bước OSRM. Không bao giờ trả chữ tiếng Anh thô. */
  function instruction(step) {
    var m = step.maneuver || {};
    var mod = m.modifier;
    var name = streetOf(step);
    var side = sideOf(mod);
    var turn = TURN[mod];

    switch (m.type) {
      case 'depart':
        return name ? 'Xuất phát trên ' + name : 'Xuất phát';
      case 'arrive':
        return side ? 'Đã đến nơi, điểm đến ở bên ' + side : 'Đã đến nơi';
      case 'turn':
        return (turn || 'Rẽ') + onto(name);
      case 'continue':
        if (!mod || mod === 'straight') return 'Đi thẳng' + (name ? ' trên ' + name : '');
        return (turn || 'Đi tiếp') + onto(name);
      case 'new name':
        return 'Đi tiếp' + onto(name);
      case 'merge':
        return 'Nhập làn' + (side ? ' bên ' + side : '') + onto(name);
      case 'on ramp':
        return 'Đi vào đường dẫn' + (side ? ' bên ' + side : '') + onto(name);
      case 'off ramp':
        return 'Rời đường chính' + (side ? ' bên ' + side : '') + onto(name);
      case 'fork':
        return 'Đi theo nhánh' + (side ? ' bên ' + side : '') + onto(name);
      case 'end of road':
        return 'Cuối đường, ' + lowerFirst(turn || 'Rẽ') + onto(name);
      case 'roundabout':
      case 'rotary':
        return 'Vào vòng xuyến' + (m.exit ? ', đi lối ra thứ ' + m.exit : '') + onto(name);
      case 'roundabout turn':
        return (turn || 'Rẽ') + ' ở vòng xuyến' + onto(name);
      case 'exit roundabout':
      case 'exit rotary':
        return 'Ra khỏi vòng xuyến' + onto(name);
      default:
        return (turn || 'Đi tiếp') + onto(name);
    }
  }

  /** Khoá biểu tượng mũi tên; trang bản đồ ánh xạ khoá → SVG. */
  function iconKey(step) {
    var m = step.maneuver || {};
    if (m.type === 'arrive') return 'arrive';
    if (/roundabout|rotary/.test(m.type || '')) return 'roundabout';
    switch (m.modifier) {
      case 'left': return 'left';
      case 'right': return 'right';
      case 'slight left': return 'slight-left';
      case 'slight right': return 'slight-right';
      case 'sharp left': return 'sharp-left';
      case 'sharp right': return 'sharp-right';
      case 'uturn': return 'uturn';
      default: return 'straight';
    }
  }

  // ------------------------------------------------------------ Hình học

  function haversine(a, b) {
    var dLat = (b[0] - a[0]) * DEG;
    var dLon = (b[1] - a[1]) * DEG;
    var s = Math.sin(dLat / 2) * Math.sin(dLat / 2)
          + Math.cos(a[0] * DEG) * Math.cos(b[0] * DEG)
          * Math.sin(dLon / 2) * Math.sin(dLon / 2);
    return 2 * EARTH_M * Math.asin(Math.min(1, Math.sqrt(s)));
  }

  function samePoint(a, b) {
    return a && b && a[0] === b[0] && a[1] === b[1];
  }

  /**
   * Gộp hình học của mọi bước thành MỘT đường [lat, lon] liên tục, kèm
   * quãng đường tích luỹ tại từng đỉnh. Mỗi bước nhớ nó bắt đầu ở mét thứ
   * bao nhiêu của đường đó — mọi phép "còn bao xa" về sau đều là phép trừ.
   */
  function buildRoute(osrm) {
    var coords = [];
    var cum = [];
    var steps = [];
    (osrm.legs || []).forEach(function (leg) {
      (leg.steps || []).forEach(function (st) {
        var pts = (st.geometry && st.geometry.coordinates) || [];
        var first = pts.length ? [pts[0][1], pts[0][0]] : coords[coords.length - 1];
        var startIdx = samePoint(first, coords[coords.length - 1])
            ? coords.length - 1 : coords.length;
        pts.forEach(function (p) {
          var ll = [p[1], p[0]];
          var last = coords[coords.length - 1];
          if (samePoint(ll, last)) return;
          cum.push(last ? cum[cum.length - 1] + haversine(last, ll) : 0);
          coords.push(ll);
        });
        steps.push({
          start: cum[Math.max(0, startIdx)] || 0,
          instruction: instruction(st),
          icon: iconKey(st),
          name: streetOf(st),
          distance: st.distance || 0,
          duration: st.duration || 0
        });
      });
    });
    return {
      coords: coords,
      cum: cum,
      steps: steps,
      total: cum.length ? cum[cum.length - 1] : 0,
      distance: osrm.distance || 0,
      duration: osrm.duration || 0
    };
  }

  /**
   * Chiếu một vị trí lên lộ trình. Trên vài trăm mét quanh xe, phép chiếu
   * phẳng (equirectangular) sai dưới 0,1% — thừa cho việc chọn đoạn đường.
   */
  function locate(route, pos) {
    var k = EARTH_M * DEG;
    var cosLat = Math.cos(pos[0] * DEG);
    var best = { along: 0, offRoute: Infinity, index: 0 };
    for (var i = 0; i + 1 < route.coords.length; i++) {
      var a = route.coords[i];
      var b = route.coords[i + 1];
      var ax = (a[1] - pos[1]) * cosLat * k;
      var ay = (a[0] - pos[0]) * k;
      var bx = (b[1] - pos[1]) * cosLat * k;
      var by = (b[0] - pos[0]) * k;
      var dx = bx - ax;
      var dy = by - ay;
      var len2 = dx * dx + dy * dy;
      var t = len2 > 0 ? Math.max(0, Math.min(1, -(ax * dx + ay * dy) / len2)) : 0;
      var px = ax + t * dx;
      var py = ay + t * dy;
      var d = Math.sqrt(px * px + py * py);
      if (d < best.offRoute) {
        best = {
          along: route.cum[i] + t * (route.cum[i + 1] - route.cum[i]),
          offRoute: d,
          index: i
        };
      }
    }
    return best;
  }

  function stepIndexAt(route, along) {
    var idx = 0;
    for (var i = 0; i < route.steps.length; i++) {
      if (route.steps[i].start <= along + 0.5) idx = i;
    }
    return idx;
  }

  function progress(route, along) {
    var i = stepIndexAt(route, along);
    var next = route.steps[Math.min(i + 1, route.steps.length - 1)];
    var remaining = Math.max(0, route.total - along);
    return {
      current: route.steps[i],
      next: next,
      after: route.steps[i + 2] || null,
      toNext: Math.max(0, next.start - along),
      remaining: remaining,
      remainingSeconds: route.total > 0 ? route.duration * remaining / route.total : 0,
      arrived: remaining <= ARRIVE_M
    };
  }

  function segmentAt(route, along) {
    var c = route.cum;
    for (var i = 0; i + 1 < c.length; i++) {
      if (along <= c[i + 1]) return i;
    }
    return Math.max(0, c.length - 2);
  }

  /** Điểm cách đầu lộ trình `along` mét — bộ mô phỏng chạy xe dùng hàm này. */
  function pointAt(route, along) {
    var c = route.coords;
    if (!c.length) return null;
    if (along <= 0) return c[0].slice();
    if (along >= route.total) return c[c.length - 1].slice();
    var i = segmentAt(route, along);
    var span = route.cum[i + 1] - route.cum[i];
    var t = span > 0 ? (along - route.cum[i]) / span : 0;
    return [c[i][0] + t * (c[i + 1][0] - c[i][0]),
            c[i][1] + t * (c[i + 1][1] - c[i][1])];
  }

  /** Hướng đi (độ, 0 = bắc, theo chiều kim đồng hồ) tại mét `along`. */
  function bearingAt(route, along) {
    var c = route.coords;
    if (c.length < 2) return 0;
    var i = segmentAt(route, along);
    var a = c[i];
    var b = c[i + 1];
    var y = (b[1] - a[1]) * Math.cos(((a[0] + b[0]) / 2) * DEG);
    var x = b[0] - a[0];
    var deg = Math.atan2(y, x) / DEG;
    return (deg + 360) % 360;
  }

  return {
    formatDistance: formatDistance,
    formatDuration: formatDuration,
    formatClock: formatClock,
    instruction: instruction,
    iconKey: iconKey,
    haversine: haversine,
    buildRoute: buildRoute,
    locate: locate,
    progress: progress,
    pointAt: pointAt,
    bearingAt: bearingAt
  };
});
