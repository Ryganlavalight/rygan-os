// Writes down where Chromium puts the parts of a page, for test-pages.sh: node test-pages.js test-pages/*.html
// It needs Playwright, the fonts that make puts into build/fonts, and Noto Color Emoji, because RYGAN's emojis take as much room as
// those. Take out the lines with parts where RYGAN's browser is meant to be different. With test-scripts/*.html, it writes down what
// the scripts say, and `git diff` shows what RYGAN's browser says instead.
const { chromium } = require('playwright'), fs = require('fs'), path = require('path');

const usual = { 'sans-serif': 'Sans', Arial: 'Sans', serif: 'Serif', 'Times New Roman': 'Serif', monospace: 'Mono', 'Courier New': 'Mono' };
const config = path.resolve('build/fonts/fonts.conf');
fs.writeFileSync(config, `<fontconfig><dir>${path.dirname(config)}/usr</dir><dir>/usr/share/fonts/truetype/noto</dir>` + Object.entries(usual).map(([name, font]) =>
  `<alias binding="same"><family>${name}</family><prefer><family>Liberation ${font}</family></prefer></alias>`).join('') + '</fontconfig>');

(async () => {
  const browser = await chromium.launch({ args: ['--font-render-hinting=none'], env: { ...process.env, FONTCONFIG_FILE: config } });
  for (const name of process.argv.slice(2).filter(name => name.includes('test-scripts'))) {
    const page = await browser.newPage({ viewport: { width: 1280, height: 728 }, reducedMotion: 'reduce' }), said = [];
    page.on('console', message => /^Failed to load|^\[Deprecation/.test(message.text()) || said.push(message.text()));
    page.on('pageerror', mistake => said.push(`Uncaught ${mistake}`));
    await page.route('**/*', route => {
      const file = path.join('test-scripts', path.basename(new URL(route.request().url()).pathname));
      return fs.existsSync(file) && fs.statSync(file).isFile() ? route.fulfill({ path: file, contentType: /js$/.test(file) ? 'text/javascript' : 'text/html' }) : route.abort();
    });
    await page.goto('http://test/' + path.basename(name));
    for (let count = -1; count < said.length; await page.waitForTimeout(700))
      count = said.length;
    fs.writeFileSync(name.replace('.html', '.txt'), said.join('\n') + '\n');
    await page.close();
  }
  for (const name of process.argv.slice(2).filter(name => !name.includes('test-scripts'))) {
    const page = await browser.newPage({ viewport: { width: 1280, height: 728 }, javaScriptEnabled: false });
    await page.route('**/*', route => route.request().url() === 'http://test/'
      ? route.fulfill({ contentType: 'text/html; charset=utf-8', path: name }) : route.abort());
    await page.goto('http://test/');
    const places = await page.evaluate(() => {
      const exact = new CSSStyleSheet();
      exact.replaceSync('* { text-rendering: geometricPrecision !important }');
      document.adoptedStyleSheets = [exact];
      return [...document.querySelectorAll('*')].flatMap((part, i) => {
        if (!i)  // for the page itself, it's how far you can scroll
          return [`0 0 0 ${document.scrollingElement.scrollWidth} ${document.scrollingElement.scrollHeight}`];
        const place = part.getBoundingClientRect();
        // Browsers have different ideas of where a part of a line starts and ends, but only one of where its letters are.
        const counts = document.body.contains(part) && !/inline$|column/.test(getComputedStyle(part).display) && (place.width || place.height);
        return counts ? [[i, place.x, place.y, place.width, place.height].map(n => +n.toFixed(1)).join(' ')] : [];
      });
    });
    fs.writeFileSync(name.replace('.html', '.txt'), places.join('\n') + '\n');
    await page.close();
  }
  await browser.close();
})();
