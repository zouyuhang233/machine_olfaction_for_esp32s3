import type { Config } from 'tailwindcss';

/** 语义色全部走 CSS 变量（RGB 三元组），这样才能同时支持 :hover 透明度与深浅主题切换 */
const rgb = (v: string) => `rgb(var(${v}) / <alpha-value>)`;

export default {
  content: ['./index.html', './src/**/*.{ts,tsx}'],
  theme: {
    extend: {
      colors: {
        canvas: rgb('--c-canvas'),
        panel: rgb('--c-panel'),
        raised: rgb('--c-raised'),
        line: rgb('--c-line'),
        ink: rgb('--c-ink'),
        muted: rgb('--c-muted'),
        faint: rgb('--c-faint'),
        emerald: rgb('--c-emerald'),
        cyan: rgb('--c-cyan'),
        amber: rgb('--c-amber'),
        rose: rgb('--c-rose'),
        violet: rgb('--c-violet'),
      },
      fontFamily: {
        sans: [
          '-apple-system',
          'BlinkMacSystemFont',
          '"SF Pro Display"',
          '"SF Pro Text"',
          '"PingFang SC"',
          '"HarmonyOS Sans SC"',
          '"Noto Sans SC"',
          '"Microsoft YaHei"',
          'system-ui',
          'sans-serif',
        ],
        mono: ['"SF Mono"', '"Cascadia Mono"', 'Consolas', 'monospace'],
      },
      fontSize: {
        '2xs': ['10.5px', { lineHeight: '14px', letterSpacing: '0.04em' }],
        xs: ['11.5px', { lineHeight: '16px' }],
        sm: ['13px', { lineHeight: '19px' }],
        base: ['14px', { lineHeight: '21px' }],
        lg: ['16px', { lineHeight: '24px' }],
        xl: ['19px', { lineHeight: '26px' }],
        '2xl': ['24px', { lineHeight: '30px', letterSpacing: '-0.01em' }],
        '3xl': ['32px', { lineHeight: '38px', letterSpacing: '-0.02em' }],
        '4xl': ['44px', { lineHeight: '50px', letterSpacing: '-0.03em' }],
        '5xl': ['58px', { lineHeight: '62px', letterSpacing: '-0.035em' }],
      },
      boxShadow: {
        card: '0 1px 0 0 rgb(var(--c-line) / 0.9), 0 18px 40px -28px rgb(0 0 0 / 0.55)',
        lift: '0 24px 60px -32px rgb(0 0 0 / 0.7)',
        glow: '0 0 0 1px rgb(var(--c-emerald) / 0.25), 0 0 32px -8px rgb(var(--c-emerald) / 0.35)',
      },
      borderRadius: {
        xl2: '18px',
      },
      keyframes: {
        'fade-up': {
          '0%': { opacity: '0', transform: 'translateY(8px)' },
          '100%': { opacity: '1', transform: 'translateY(0)' },
        },
        'pulse-dot': {
          '0%, 100%': { opacity: '1', transform: 'scale(1)' },
          '50%': { opacity: '0.45', transform: 'scale(0.85)' },
        },
        'slide-in': {
          '0%': { transform: 'translateX(24px)', opacity: '0' },
          '100%': { transform: 'translateX(0)', opacity: '1' },
        },
      },
      animation: {
        'fade-up': 'fade-up 0.5s cubic-bezier(0.16,1,0.3,1) both',
        'pulse-dot': 'pulse-dot 1.8s ease-in-out infinite',
        'slide-in': 'slide-in 0.28s cubic-bezier(0.16,1,0.3,1) both',
      },
    },
  },
  plugins: [],
} satisfies Config;
