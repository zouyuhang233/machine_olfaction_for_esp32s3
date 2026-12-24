import { Suspense, useEffect, useRef } from 'react';
import { BrowserRouter, Navigate, Route, Routes, useLocation } from 'react-router-dom';
import { Layout } from './components/Layout';
import { ThemeProvider } from './app/ThemeContext';
import { ToastProvider } from './app/ToastContext';
import { TokenProvider } from './app/TokenContext';
import { OverviewProvider } from './app/OverviewContext';
import { LiveRelayProvider } from './app/LiveRelayContext';
import {
  AnalyticsLazy,
  DatabaseLazy,
  DatasetLazy,
  ExportLazy,
  HomeLazy,
  getRouteOrder,
} from './app/routes';

const basename = import.meta.env.BASE_URL;

function RouteFallback() {
  return (
    <div className="mx-auto flex min-h-[55vh] max-w-[1160px] items-center justify-center px-6">
      <div className="h-6 w-6 animate-spin rounded-full border-2 border-emerald/25 border-t-emerald" />
    </div>
  );
}

/** 方向感知纯 GPU 合成层页面切换容器 */
function AnimatedRoutes() {
  const location = useLocation();
  const prevOrderRef = useRef(getRouteOrder(location.pathname));
  const currentOrder = getRouteOrder(location.pathname);

  let animClass = 'page-enter-fade';
  if (currentOrder > prevOrderRef.current) animClass = 'page-enter-right';
  else if (currentOrder < prevOrderRef.current) animClass = 'page-enter-left';

  useEffect(() => {
    prevOrderRef.current = currentOrder;
  }, [currentOrder]);

  return (
    <div key={location.pathname} className={`page-stage ${animClass}`}>
      <Suspense fallback={<RouteFallback />}>
        <Routes location={location}>
          <Route path="/" element={<HomeLazy />} />
          <Route path="/dataset" element={<DatasetLazy />} />
          <Route path="/analytics" element={<AnalyticsLazy />} />
          <Route path="/export" element={<ExportLazy />} />
          <Route path="/database" element={<DatabaseLazy />} />
          <Route path="*" element={<Navigate to="/" replace />} />
        </Routes>
      </Suspense>
    </div>
  );
}

export default function App() {
  return (
    <ThemeProvider>
      <ToastProvider>
        <TokenProvider>
          <OverviewProvider>
            <LiveRelayProvider>
              <BrowserRouter basename={basename}>
                <Layout>
                  <AnimatedRoutes />
                </Layout>
              </BrowserRouter>
            </LiveRelayProvider>
          </OverviewProvider>
        </TokenProvider>
      </ToastProvider>
    </ThemeProvider>
  );
}
