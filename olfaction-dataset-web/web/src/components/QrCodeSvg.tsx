import { useEffect, useState } from 'react';
import QRCode from 'qrcode';

type Props = {
  value: string;
  size?: number;
  className?: string;
};

/** 纯前端本地生成的矢量二维码（零外网请求），用于手机扫码直达 H5 */
export function QrCodeSvg({ value, size = 124, className = '' }: Props) {
  const [svg, setSvg] = useState<string>('');

  useEffect(() => {
    let alive = true;
    QRCode.toDataURL(value, {
      width: size * 2,
      margin: 1,
      errorCorrectionLevel: 'M',
      color: {
        dark: '#0B1220',
        light: '#FFFFFF',
      },
    })
      .then((url) => {
        if (alive) setSvg(url);
      })
      .catch(() => {
        if (alive) setSvg('');
      });
    return () => {
      alive = false;
    };
  }, [value, size]);

  if (!svg) {
    return (
      <div
        className={`flex items-center justify-center rounded-xl bg-white/95 text-[10px] text-slate-400 ${className}`}
        style={{ width: size, height: size }}
      >
        QR
      </div>
    );
  }

  return (
    <img
      src={svg}
      alt={`扫码打开 ${value}`}
      width={size}
      height={size}
      className={`rounded-xl bg-white p-1.5 shadow-md ${className}`}
    />
  );
}
