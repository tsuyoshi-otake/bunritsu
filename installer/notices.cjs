'use strict';
// Cargo.lock に対応したライセンスを、開発環境のパスを出力せずにまとめる。
const {execFileSync}=require('node:child_process');
const {readFileSync, readdirSync, writeFileSync, statSync}=require('node:fs');
const {join, dirname}=require('node:path');
const [core, output, exe]=process.argv.slice(2);
const bytes=readFileSync(exe);
for (const encoding of ['utf8','utf16le']) {
  for (const prefix of [process.env.USERPROFILE,core,dirname(core),'C:'+'\\Users\\']) {
    if (prefix && (bytes.includes(Buffer.from(prefix,encoding)) ||
        bytes.includes(Buffer.from(prefix.replaceAll('\\','/'),encoding)))) {
      throw Error('バイナリにローカルのパスが残っています');
    }
  }
}
const metadata=JSON.parse(execFileSync('cargo',['metadata','--format-version','1','--offline',
  '--locked','--filter-platform','x86_64-pc-windows-msvc'],{cwd:core,encoding:'utf8',maxBuffer:16*1024*1024}));
const sections=[
  '文律 Windows 版 / Bunritsu for Windows',
  'この配布物に含まれる辞書、モデル、推論ランタイムの出典と利用条件は assets 内の LICENSE、NOTICE および otak-lsp-NOTICES.txt を参照してください。文律 Core は別リポジトリのライブラリです。',
  'Microsoft Visual C++ runtime / Copyright Microsoft Corporation. All rights reserved.',
  'The following notices apply to the Rust dependencies used to build Bunritsu Core.'
];
for (const pkg of metadata.packages.filter(p=>p.source)) {
  const folder=dirname(pkg.manifest_path);
  const files=readdirSync(folder).filter(p=>/^(licen[cs]e|notice|copying)/i.test(p)&&statSync(join(folder,p)).isFile());
  if(!files.length)throw Error('利用条件を確認してください '+pkg.name);
  sections.push('==== '+pkg.name+' '+pkg.version+' ('+pkg.license+') ====');
  for (const file of files)sections.push(readFileSync(join(folder,file),'utf8').trim());
}
writeFileSync(join(output,'THIRD-PARTY.txt'),sections.join('\n\n')+'\n');
