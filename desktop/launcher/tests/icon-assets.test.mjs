import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { inflateSync } from "node:zlib";

const base = new URL("../src-tauri/", import.meta.url);
const read = name => readFileSync(new URL(name, base));
function png(bytes, size) {
  assert.deepEqual([...bytes.subarray(0, 8)], [137,80,78,71,13,10,26,10]);
  assert.equal(bytes.toString("ascii",12,16),"IHDR");
  assert.equal(bytes.readUInt32BE(16),size);
  assert.equal(bytes.readUInt32BE(20),size);
  assert.equal(bytes[24],8,"8-bit samples");
  assert.equal(bytes[25],6,"RGBA PNG");
  assert.equal(bytes[28],0,"not interlaced");
  const chunks = [];
  let ended = false;
  for(let off=8;off<bytes.length;) {
    const n=bytes.readUInt32BE(off);
    const kind=bytes.toString("ascii",off+4,off+8);
    assert.ok(off+12+n<=bytes.length);
    if(kind==="IDAT") chunks.push(bytes.subarray(off+8,off+8+n));
    off+=12+n;
    if(kind==="IEND") {assert.equal(off,bytes.length);ended=true;break;}
  }
  assert.ok(ended && chunks.length);
  assert.equal(inflateSync(Buffer.concat(chunks)).length,size*(size*4+1));
}

test("all Tauri bundle icon paths exist and have RGBA dimensions", () => {
  const config=JSON.parse(read("tauri.conf.json").toString("utf8"));
  assert.deepEqual(config.bundle.icon,["icons/32x32.png","icons/128x128.png","icons/128x128@2x.png","icons/icon.icns","icons/icon.ico"]);
  for(const name of config.bundle.icon) assert.ok(read(name).length>0);
  for(const [name,size] of [["32x32.png",32],["128x128.png",128],["128x128@2x.png",256],["icon.png",512]]) png(read("icons/"+name),size);
});

test("Windows Resource ICO has every standard frame and valid image payload", () => {
  const b=read("icons/icon.ico");
  assert.equal(b.readUInt16LE(0),0);assert.equal(b.readUInt16LE(2),1);
  const sizes=[16,24,32,48,64,128,256];
  assert.equal(b.readUInt16LE(4),sizes.length);
  let next=6+16*sizes.length;
  for(let i=0;i<sizes.length;i++) {
    const o=6+16*i,size=sizes[i];
    assert.equal(b[o]||256,size);assert.equal(b[o+1]||256,size);
    assert.equal(b.readUInt16LE(o+4),1);assert.equal(b.readUInt16LE(o+6),32);
    const n=b.readUInt32LE(o+8),off=b.readUInt32LE(o+12);
    assert.equal(off,next);assert.ok(n>0&&off+n<=b.length);
    png(b.subarray(off,off+n),size);next=off+n;
  }
  assert.equal(next,b.length);
});

test("macOS ICNS has standard and retina PNG frames with valid lengths", () => {
  const b=read("icons/icon.icns");
  assert.equal(b.toString("ascii",0,4),"icns");assert.equal(b.readUInt32BE(4),b.length);
  const sizes={ic07:128,ic08:256,ic09:512,ic10:1024,ic11:32,ic12:64,ic13:256,ic14:512};
  const seen=new Set();
  for(let o=8;o<b.length;) {
    const type=b.toString("ascii",o,o+4),n=b.readUInt32BE(o+4);
    assert.ok(n>=8&&o+n<=b.length);
    if(type!=="TOC ") {assert.ok(type in sizes);png(b.subarray(o+8,o+n),sizes[type]);seen.add(type);}
    o+=n;
  }
  assert.deepEqual([...seen].sort(),Object.keys(sizes).sort());
});
