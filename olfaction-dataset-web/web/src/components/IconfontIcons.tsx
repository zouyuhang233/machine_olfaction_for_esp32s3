/** 阿里巴巴 iconfont 线性风格矢量图标（currentColor 适配浅/深双主题） */

export function IconCsvFile({ size = 16, className = '' }: { size?: number; className?: string }) {
  return (
    <svg
      viewBox="0 0 1024 1024"
      width={size}
      height={size}
      fill="none"
      aria-hidden="true"
      className={className}
    >
      <path
        d="M640 128H256a64 64 0 0 0-64 64v640a64 64 0 0 0 64 64h512a64 64 0 0 0 64-64V320L640 128z"
        stroke="currentColor"
        strokeWidth="62"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
      <path
        d="M624 128v176a32 32 0 0 0 32 32h176"
        stroke="currentColor"
        strokeWidth="58"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
      <text
        x="512"
        y="690"
        textAnchor="middle"
        fill="currentColor"
        fontSize="248"
        fontWeight="700"
        fontFamily="system-ui, -apple-system, sans-serif"
        letterSpacing="6"
      >
        CSV
      </text>
    </svg>
  );
}

export function IconDownloadLine({ size = 14, className = '' }: { size?: number; className?: string }) {
  return (
    <svg
      viewBox="0 0 1024 1024"
      width={size}
      height={size}
      fill="none"
      aria-hidden="true"
      className={className}
    >
      <path
        d="M512 160v480m0 0L320 448m192 192l192-192"
        stroke="currentColor"
        strokeWidth="72"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
      <path
        d="M192 704v96a64 64 0 0 0 64 64h512a64 64 0 0 0 64-64v-96"
        stroke="currentColor"
        strokeWidth="72"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    </svg>
  );
}
