const fs = require('node:fs');
const path = require('node:path');

const root = path.resolve(__dirname, '..');
const { Resvg } = require(path.join(root, 'out/icon-tools/node_modules/@resvg/resvg-js'));
const iconFolder = path.join(root, 'assets/icons');
const svg = fs.readFileSync(path.join(iconFolder, 'nuvio.svg'));

// Smaller icon entries use a 32-bit DIB with an AND mask for Win32 consumers.
function makeDib(pixels, size) {
  const maskStride = Math.ceil(size / 32) * 4;
  const bitmapBytes = size * size * 4;
  const data = Buffer.alloc(40 + bitmapBytes + maskStride * size);
  data.writeUInt32LE(40, 0);
  data.writeInt32LE(size, 4);
  data.writeInt32LE(size * 2, 8);
  data.writeUInt16LE(1, 12);
  data.writeUInt16LE(32, 14);
  data.writeUInt32LE(bitmapBytes, 20);
  for (let y = 0; y < size; ++y) {
    const row = size - 1 - y;
    for (let x = 0; x < size; ++x) {
      const source = (y * size + x) * 4;
      const offset = 40 + (row * size + x) * 4;
      const alpha = pixels[source + 3];
      if (alpha) {
        data[offset] = Math.round(pixels[source + 2] * 255 / alpha);
        data[offset + 1] = Math.round(pixels[source + 1] * 255 / alpha);
        data[offset + 2] = Math.round(pixels[source] * 255 / alpha);
        data[offset + 3] = alpha;
      } else {
        data[40 + bitmapBytes + row * maskStride + (x >> 3)] |= 0x80 >> (x & 7);
      }
    }
  }
  return data;
}

const sizes = [16, 20, 24, 28, 32, 40, 48, 56, 64, 96, 128, 256];
const images = sizes.map(size => {
  const image = new Resvg(svg, { fitTo: { mode: 'width', value: size } }).render();
  return size >= 128 ? image.asPng() : makeDib(image.pixels, size);
});
const header = Buffer.alloc(6 + sizes.length * 16);
header.writeUInt16LE(1, 2);
header.writeUInt16LE(sizes.length, 4);
let offset = header.length;
images.forEach((image, index) => {
  const entry = 6 + index * 16;
  header[entry] = header[entry + 1] = sizes[index] === 256 ? 0 : sizes[index];
  header.writeUInt16LE(1, entry + 4);
  header.writeUInt16LE(32, entry + 6);
  header.writeUInt32LE(image.length, entry + 8);
  header.writeUInt32LE(offset, entry + 12);
  offset += image.length;
});
const target = path.join(iconFolder, 'windock.ico');
fs.writeFileSync(target, Buffer.concat([header, ...images]));
console.log(`Prepared ${path.basename(target)} (${sizes.join(', ')} px; ${offset} bytes)`);
