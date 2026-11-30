const fs = require('node:fs');
const path = require('node:path');

const root = path.resolve(__dirname, '..');
const { Resvg } = require(path.join(root, 'out/icon-tools/node_modules/@resvg/resvg-js'));
const collections = [
    { directory: 'whitesur', names: ['settings', 'folder', 'recycle-bin', 'recycle-full'] },
    { directory: 'fluent-emoji-flat', names: ['desktop'] }
];

for (const collection of collections) {
    const folder = path.join(root, 'assets/icons', collection.directory);
    for (const name of collection.names) {
        const svg = fs.readFileSync(path.join(folder, `${name}.svg`));
        const renderer = new Resvg(svg, {
            fitTo: { mode: 'width', value: 256 },
            font: { loadSystemFonts: false }
        });
        const png = renderer.render().asPng();
        fs.writeFileSync(path.join(folder, `${name}.png`), png);
        console.log(`${collection.directory}/${name}.png: ${png.length} bytes`);
    }
}
