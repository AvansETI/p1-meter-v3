// Renders SVG files to PNG on a white background: node svg2png.mjs in.svg out.png [width]
import { chromium } from 'playwright-core';

const [, , input, output, width = '1600'] = process.argv;
const browser = await chromium.launch({
  executablePath: `${process.env.HOME}/.cache/ms-playwright/chromium_headless_shell-1248/chrome-headless-shell-linux64/chrome-headless-shell`,
});
const page = await browser.newPage({ viewport: { width: Number(width), height: 800 } });
await page.goto(`file://${input}`);
const size = await page.evaluate(() => {
  const svg = document.querySelector('svg');
  const vb = svg.viewBox.baseVal;
  return { w: vb.width, h: vb.height };
});
const w = Number(width);
const h = Math.ceil((w * size.h) / size.w);
await page.setViewportSize({ width: w, height: h });
await page.setContent(
  `<html><body style="margin:0;background:#fff"><img src="file://${input}" style="width:${w}px;height:${h}px;display:block"></body></html>`,
);
await page.waitForTimeout(300);
await page.screenshot({ path: output, fullPage: true });
await browser.close();
