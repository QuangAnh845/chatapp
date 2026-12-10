import { defineConfig } from '@playwright/test'

const testPort = Number(process.env.UI_TEST_PORT ?? 5173)

export default defineConfig({
  testDir: './e2e',
  timeout: 30000,
  workers: 1,
  fullyParallel: false,
  reporter: 'list',
  use: { channel: 'chromium', baseURL: `http://127.0.0.1:${testPort}`, viewport: { width: 1440, height: 900 },
    screenshot: 'only-on-failure', trace: 'retain-on-failure',
    launchOptions: { args: ['--enable-unsafe-swiftshader'] } },
  webServer: { command: 'node scripts/e2e-server.mjs', url: `http://127.0.0.1:${testPort}/health`,
    reuseExistingServer: false, timeout: 30000 },
})
