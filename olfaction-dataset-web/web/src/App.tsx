import { BrowserRouter, Navigate, Route, Routes } from 'react-router-dom';
import { Layout } from './components/Layout';
import { ThemeProvider } from './app/ThemeContext';
import { ToastProvider } from './app/ToastContext';
import { TokenProvider } from './app/TokenContext';
import { OverviewProvider } from './app/OverviewContext';
import { Home } from './pages/Home';
import { Dataset } from './pages/Dataset';
import { Analytics } from './pages/Analytics';
import { ExportPage } from './pages/Export';
import { DatabasePage } from './pages/Database';

const basename = import.meta.env.BASE_URL;

export default function App() {
  return (
    <ThemeProvider>
      <ToastProvider>
        <TokenProvider>
          <OverviewProvider>
            <BrowserRouter basename={basename}>
              <Layout>
                <Routes>
                  <Route path="/" element={<Home />} />
                  <Route path="/dataset" element={<Dataset />} />
                  <Route path="/analytics" element={<Analytics />} />
                  <Route path="/export" element={<ExportPage />} />
                  <Route path="/database" element={<DatabasePage />} />
                  <Route path="*" element={<Navigate to="/" replace />} />
                </Routes>
              </Layout>
            </BrowserRouter>
          </OverviewProvider>
        </TokenProvider>
      </ToastProvider>
    </ThemeProvider>
  );
}
