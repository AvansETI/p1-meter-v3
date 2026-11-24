// Renders ontwerp.html to an A4 PDF.
import { chromium } from 'playwright-core';

const dir = new URL('./', import.meta.url).pathname;
const browser = await chromium.launch({
  executablePath: `${process.env.HOME}/.cache/ms-playwright/chromium_headless_shell-1248/chrome-headless-shell-linux64/chrome-headless-shell`,
});
const page = await browser.newPage();
await page.goto(`file://${dir}ontwerp.html`, { waitUntil: 'networkidle' });
await page.evaluate(() => document.fonts.ready);
await page.pdf({
  path: `${dir}SmartMeter-v3-ESP32-C3-ontwerp.pdf`,
  format: 'A4',
  printBackground: true,
  preferCSSPageSize: true,
  displayHeaderFooter: true,
  headerTemplate: '<span></span>',
  footerTemplate: '<div style="font-size:7pt;color:#5a6475;width:100%;text-align:center;font-family:sans-serif">SmartMeter DIY v3 – hardwareontwerp · pagina <span class="pageNumber"></span>/<span class="totalPages"></span></div>',
});
await browser.close();
