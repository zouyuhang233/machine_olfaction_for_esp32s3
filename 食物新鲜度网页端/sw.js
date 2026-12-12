/* 仅缓存静态外壳；蓝牙数据全部走实时链路，不进缓存 */

const CACHE = 'olffresh-shell-v2.1.0';
const SHELL = [
  './',
  './index.html',
  './manifest.webmanifest',
  './assets/css/app.css',
  './assets/js/app.js',
  './assets/js/dom.js',
  './assets/js/store.js',
  './assets/js/protocol.js',
  './assets/js/live.js',
  './assets/js/ui.js',
  './assets/js/sim.js',
  './assets/js/charts.js',
  './assets/js/particles.js',
  './assets/js/views/device.js',
  './assets/js/views/monitor.js',
  './assets/js/views/detect.js',
  './assets/js/views/settings.js',
  './assets/js/views/diagnostics.js',
  './assets/icons/icon-192.png',
  './assets/icons/icon-512.png',
  './assets/icons/apple-touch-icon.png',
  './assets/icons/logo.png',
];

self.addEventListener('install', (event) => {
  event.waitUntil(
    caches.open(CACHE).then((cache) => cache.addAll(SHELL)).then(() => self.skipWaiting()),
  );
});

self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches.keys().then((keys) => Promise.all(
      keys.filter((key) => key !== CACHE).map((key) => caches.delete(key)),
    )).then(() => self.clients.claim()),
  );
});

self.addEventListener('fetch', (event) => {
  const { request } = event;
  if (request.method !== 'GET') return;
  const url = new URL(request.url);
  if (url.origin !== location.origin) return;
  if (url.pathname.includes('/api/') || url.pathname.endsWith('/ws') || url.pathname.endsWith('/device')) return;
  event.respondWith(
    caches.match(request).then((cached) => {
      const network = fetch(request).then((response) => {
        if (response.ok) {
          const copy = response.clone();
          caches.open(CACHE).then((cache) => cache.put(request, copy));
        }
        return response;
      }).catch(() => cached);
      return cached || network;
    }),
  );
});
