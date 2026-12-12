import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';

/**
 * 生产：静态产物部署在 https://zouyuhang.online/olfaction/
 * 开发：vite dev 同样挂在 /olfaction/ 下，/olfaction/api 反代到本机 3016
 */
export default defineConfig({
  base: '/olfaction/',
  plugins: [react()],
  server: {
    port: 5173,
    proxy: {
      '/olfaction/api': {
        target: 'http://127.0.0.1:3016',
        changeOrigin: true,
        rewrite: (p) => p.replace(/^\/olfaction/, ''),
      },
    },
  },
  build: {
    outDir: 'dist',
    sourcemap: false,
    chunkSizeWarningLimit: 1200,
    rollupOptions: {
      output: {
        manualChunks: {
          echarts: ['echarts'],
          three: ['three'],
          gsap: ['gsap', '@gsap/react'],
          react: ['react', 'react-dom', 'react-router-dom'],
        },
      },
    },
  },
});
