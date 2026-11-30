const fs = require('node:fs');
const path = require('node:path');

// Match the existing settings sidebar mark, with native ICO sizes and no runtime dependency.
function rounded(x, y, left, top, right, bottom, radius) {
  if (x < left || x >= right || y < top || y >= bottom) return false;
  const cx = Math.max(left + radius, Math.min(right - radius, x));
  const cy = Math.max(top + radius, Math.min(bottom - radius, y));
  return (x - cx) ** 2 + (y - cy) ** 2 <= radius ** 2;
}

const sizes = [16, 20, 24, 32, 40, 48, 64];
const images = sizes.map(size => {
  const maskStride = Math.ceil(size / 32) * 4;
  const data = Buffer.alloc(40 + size * size * 4 + maskStride * size);
  data.writeUInt32LE(40, 0);
  data.writeInt32LE(size, 4);
  data.writeInt32LE(size * 2, 8);
  data.writeUInt16LE(1, 12);
  data.writeUInt16LE(32, 14);
  data.writeUInt32LE(size * size * 4, 20);
  for (let y = 0; y < size; ++y) {
    for (let x = 0; x < size; ++x) {
      let coverage = 0, white = 0;
      for (let sy = 0; sy < 8; ++sy) {
        for (let sx = 0; sx < 8; ++sx) {
          const px = (x + (sx + 0.5) / 8) * 32 / size;
          const py = (y + (sy + 0.5) / 8) * 32 / size;
          if (!rounded(px, py, 2, 2, 30, 30, 7)) continue;
          ++coverage;
          if ([8, 14, 20].some(left => rounded(px, py, left, 10, left + 4, 20, 1.5)) ||
              rounded(px, py, 8, 22, 24, 23.5, 0.75)) ++white;
        }
      }
      const row = size - 1 - y;
      const offset = 40 + (row * size + x) * 4;
      if (coverage) {
        const mix = white / coverage;
        data[offset] = Math.round(230 + 25 * mix);
        data[offset + 1] = Math.round(106 + 149 * mix);
        data[offset + 2] = Math.round(255 * mix);
        data[offset + 3] = Math.round(coverage * 255 / 64);
      } else {
        data[40 + size * size * 4 + row * maskStride + (x >> 3)] |= 0x80 >> (x & 7);
      }
    }
  }
  return data;
});
const header = Buffer.alloc(6 + sizes.length * 16);
header.writeUInt16LE(1, 2);
header.writeUInt16LE(sizes.length, 4);
let offset = header.length;
images.forEach((image, index) => {
  const entry = 6 + index * 16;
  header[entry] = header[entry + 1] = sizes[index];
  header.writeUInt16LE(1, entry + 4);
  header.writeUInt16LE(32, entry + 6);
  header.writeUInt32LE(image.length, entry + 8);
  header.writeUInt32LE(offset, entry + 12);
  offset += image.length;
});
const target = path.join(__dirname, '../assets/icons/windock.ico');
fs.writeFileSync(target, Buffer.concat([header, ...images]));
console.log(`Prepared ${path.basename(target)} (${sizes.join(', ')} px; ${offset} bytes)`);
