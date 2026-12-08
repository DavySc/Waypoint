// Makes res/waypoint.ico from assets/icon/*.svg: Chromium draws each size
// into /tmp, Pillow packs them.  From the repository root:
//   node shell/windows/tools/make_icon.js && python3 -c "from PIL import Image; s=[16,20,24,32,40,48,64,128,256]; i={n: Image.open(f'/tmp/i{n}.png').convert('RGBA') for n in s}; i[256].save('shell/windows/res/waypoint.ico', format='ICO', sizes=[(n, n) for n in s], append_images=[i[n] for n in s[:-1]])"
const { chromium } = require('playwright');
const fs = require('fs');
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage();
  for (const [file, sizes] of [['waypoint-small.svg',[16,20,24,32]],['waypoint.svg',[40,48,64,128,256]]]) {
    const svg = fs.readFileSync('assets/icon/'+file,'utf8');
    for (const s of sizes) {
      await p.setViewportSize({width:s,height:s});
      await p.setContent(`<html><body style="margin:0;background:transparent">${svg.replace('<svg ', `<svg width="${s}" height="${s}" `)}</body></html>`);
      await p.screenshot({path:`/tmp/i${s}.png`, omitBackground:true});
    }
  }
  await b.close();
})();
