// HomeDesk: servidor do celular velho. Node puro, sem dependencias.
//   node servidor.js          liga (porta 8899)
//   node servidor.js senha    cria ou troca as senhas
'use strict';
const http = require('http'), fs = require('fs'), os = require('os'), net = require('net'), path = require('path'), crypto = require('crypto'), dgram = require('dgram');
const { execFile, spawn } = require('child_process');
const VERSAO = '1.6.0', PORTA = +(process.env.HD_PORTA || 8899);
const CASA = os.homedir(), DIR = path.join(CASA, '.homedesk'), PONTE = path.join(CASA, '.ponte-lumen'), AQUI = __dirname;
const REPO = 'eualexsantos1353-code/androidtv', APP = 'app.stremioorigin.tv', GH = process.env.HD_GH || 'https://api.github.com';
fs.mkdirSync(DIR, { recursive: true, mode: 0o700 }); fs.mkdirSync(PONTE, { recursive: true, mode: 0o700 });
const CONF = path.join(DIR, 'conf.json');
let conf = {}; try { conf = JSON.parse(fs.readFileSync(CONF, 'utf8')); } catch {}
conf.sessoes ||= {}; conf.macs ||= []; conf.id ||= crypto.randomBytes(12).toString('hex');
const guarda = () => { fs.writeFileSync(CONF + '.t', JSON.stringify(conf), { mode: 0o600 }); fs.renameSync(CONF + '.t', CONF); };
const le = f => { try { return fs.readFileSync(f, 'utf8').trim(); } catch { return ''; } };
const espera = ms => new Promise(r => setTimeout(r, ms));
const hash = x => crypto.createHash('sha256').update(x).digest('hex');
const cifra = (s, sal = crypto.randomBytes(16).toString('hex')) => sal + ':' + crypto.scryptSync(s, sal, 32).toString('hex');
const confere = (s, g) => { if (!g) return false; const [sal, h] = g.split(':'); return crypto.timingSafeEqual(Buffer.from(h, 'hex'), crypto.scryptSync(s, sal, 32)); };

if (process.argv[2] === 'senha') { senhas(); return; }
function pergunta(t) {
  return new Promise(ok => {
    const e = process.stdin; e.setRawMode?.(true); e.resume(); e.setEncoding('utf8'); let s = ''; process.stdout.write(t);
    const f = d => { for (const c of d) { if (c === '\u0003') process.exit(1); if (c === '\r' || c === '\n') { e.removeListener('data', f); e.setRawMode?.(false); e.pause(); process.stdout.write('\n'); return ok(s); } if (c === '\u007f' || c === '\b') { if (s) { s = s.slice(0, -1); process.stdout.write('\b \b'); } } else { s += c; process.stdout.write('*'); } } };
    e.on('data', f);
  });
}
async function senhas() {
  console.log('\nCrie uma senha so para o HomeDesk. Nao use a do banco nem a do e-mail.');
  let a; for (;;) { a = await pergunta('Sua senha (6 ou mais): '); if (a.length < 6) { console.log('Curta demais.'); continue; } if (a === await pergunta('Repete: ')) break; console.log('Ficaram diferentes. De novo.'); }
  let b; for (;;) { b = await pergunta('Senha so da TV, para outra pessoa (Enter para pular): '); if (!b) break; if (b.length < 4) { console.log('Use 4 ou mais.'); continue; } if (b === a) { console.log('Tem que ser diferente da sua.'); continue; } break; }
  conf.dono = cifra(a); conf.tv = b ? cifra(b) : ''; conf.sessoes = {}; guarda(); console.log('Senha guardada.');
}

// ---------- comandos ----------
const roda = (cmd, args, ms = 10000, op = {}) => new Promise(r => execFile(cmd, args, { timeout: ms, maxBuffer: 40e6, ...op }, (e, so, se) => r({ ok: !e, so: so ?? '', se: String(se ?? '') })));
const tvIp = () => (le(path.join(PONTE, 'conf')).match(/^TV_IP=([0-9.]+)$/m) || [])[1] || '';
const tvId = () => tvIp() + ':5555';
const adb = (args, ms, op) => roda('adb', ['-s', tvId(), ...args], ms, op);
const aberta = (ip, porta = 5555, ms = 1200) => new Promise(r => { const s = net.connect({ host: ip, port: porta }); const f = v => { s.destroy(); r(v); }; s.setTimeout(ms, () => f(false)); s.on('connect', () => f(true)); s.on('error', () => f(false)); });
async function tvConecta() { // 'ok' | 'fora' | 'recusou' | 'semip'
  const ip = tvIp(); if (!ip) return 'semip';
  if (!await aberta(ip)) return 'fora';
  let s = await roda('adb', ['-s', tvId(), 'get-state'], 5000);
  if (s.so.trim() !== 'device') { await roda('adb', ['connect', tvId()], 8000); s = await roda('adb', ['-s', tvId(), 'get-state'], 5000); }
  return s.so.trim() === 'device' ? 'ok' : 'recusou';
}

// Uma sessao aberta com a TV: cada tecla vai por ela e responde bem mais rapido.
let shell = null, shellIp = '';
function manda(linha) {
  if (!shell || shellIp !== tvId()) {
    shell?.kill(); shellIp = tvId();
    const s = spawn('adb', ['-s', shellIp, 'shell'], { stdio: ['pipe', 'ignore', 'ignore'] }); shell = s;
    s.on('error', () => { if (shell === s) shell = null; }); s.on('exit', () => { if (shell === s) shell = null; }); s.stdin.on('error', () => {});
  }
  shell.stdin.write(linha + '\n');
}

const NOMES = { [APP]: 'Lumen', 'com.google.android.youtube.tv': 'YouTube', 'com.netflix.ninja': 'Netflix', 'com.amazon.amazonvideo.livingroom': 'Prime Video', 'com.disney.disneyplus': 'Disney+', 'com.wbd.stream': 'Max', 'com.spotify.tv.android': 'Spotify', 'com.crunchyroll.crunchyroid': 'Crunchyroll', 'com.globo.globotv': 'Globoplay', 'io.freemytv': 'Free My TV', 'com.nuvio.tv': 'Nuvio', 'br.com.saimo.tv': 'Saimo', 'com.apple.atve.androidtv.appletv': 'Apple TV', 'com.plexapp.android': 'Plex', 'org.jellyfin.androidtv': 'Jellyfin', 'org.videolan.vlc': 'VLC', 'com.android.vending': 'Play Store', 'com.android.tv.settings': 'Configurações', 'com.google.android.apps.tv.launcherx': 'Início da TV' };
const nome = p => NOMES[p] || (/(lumen|vibe)/i.test(p) ? 'Vibe' : p.split('.').filter(x => !/^(com|br|tv|android|app|org|net|io|androidtv)$/.test(x)).pop() || p).replace(/^./, c => c.toUpperCase());

// O Lumen anota o que esta passando num arquivo da pasta dele (src/core/agora.c). So vale com ele aberto e a anotacao fresca.
const artes = new Map(); const arte = u => { if (typeof u !== 'string' || u.length > 600 || !/^https:\/\/[a-z0-9-]+(\.[a-z0-9-]+)+\//i.test(u)) return ''; const h = hash(u).slice(0, 20); artes.delete(h); artes.set(h, u); if (artes.size > 30) artes.delete(artes.keys().next().value); return h; };
const txt = (x, n = 160) => String(x ?? '').slice(0, n), se = (t, e) => t > 0 && e >= 0 ? `T${t} E${e}` : e > 0 ? `Episódio ${e}` : '';
if (conf.continua?.url) arte(conf.continua.url);
function leLumen(n, bruto, lig) {
  let j; try { j = JSON.parse(bruto); } catch { return; } const c = j.continua, a = j.toca;
  if (c || (!a && conf.continua)) { const novo = c ? { nome: txt(c.nome), sub: c.tipo === 'series' ? se(+c.t, +c.e) : 'Filme', novos: +c.novos || 0, feito: Math.min(1, Math.max(0, +c.feito || 0)), arte: arte(c.arte), url: arte(c.arte) ? c.arte : '' } : null; if (JSON.stringify(novo) !== JSON.stringify(conf.continua || null)) { conf.continua = novo; guarda(); } }
  if (!a || n.app?.id !== APP || !(lig - j.em < 45000 && lig >= j.em - 2000)) return; const x = a.prox, dur = +a.dur || 0;
  n.toca = { id: APP, app: 'Lumen', toca: +a.estado !== 2, titulo: txt(a.nome), sub: [a.tipo === 'movie' ? 'Filme' : se(+a.t, +a.e), txt(a.ep, 100)].filter(Boolean).join(' · '), pos: Math.round(Math.min(dur || 1e9, (+a.pos || 0) + (+a.estado === 1 ? lig - j.em : 0))), dur, em: Date.now(), arte: arte(a.arte), prox: x ? { se: txt(x.se, 40), ep: txt(x.ep, 120) } : null };
}
async function pegaArte(h) { // baixa a capa uma vez e guarda no Moto
  const u = artes.get(h); if (!u) throw 'Sem capa'; const d = path.join(DIR, 'capas'), f = path.join(d, h); let b; try { b = fs.readFileSync(f); } catch {}
  if (!b) { const r = await fetch(u, { signal: AbortSignal.timeout(15000) }); if (!r.ok || !r.url.startsWith('https://')) throw 'Sem capa'; b = Buffer.from(await r.arrayBuffer()); if (b.length > 5e6 || !tipoDe(b)) throw 'Sem capa'; fs.mkdirSync(d, { recursive: true }); fs.writeFileSync(f, b); const l = fs.readdirSync(d).map(x => [x, fs.statSync(path.join(d, x)).mtimeMs]).sort((p, q) => q[1] - p[1]); for (const [x] of l.slice(40)) fs.rmSync(path.join(d, x), { force: true }); }
  return b;
}
const tipoDe = b => b.length < 100 ? '' : b.readUInt32BE(0) === 0x89504e47 ? 'image/png' : b.readUInt16BE(0) === 0xffd8 ? 'image/jpeg' : b.toString('latin1', 0, 4) === 'RIFF' && b.toString('latin1', 8, 12) === 'WEBP' ? 'image/webp' : '';
let tv = { estado: 'semip' }, tvEm = 0, tvIndo = null;
const SEP = '@@hd@@';
function leTv(novo) {
  if (!novo && Date.now() - tvEm < 3500) return Promise.resolve(tv);
  return tvIndo ||= (async () => {
    const estado = await tvConecta(), n = { estado, ip: tvIp() };
    if (estado === 'ok') {
      const { so } = await adb(['shell', [`dumpsys power | grep -m1 mWakefulness=`, `dumpsys activity activities | grep -m1 -E 'topResumedActivity|mResumedActivity'`, `cmd media_session volume --stream 3 --get 2>/dev/null | grep -i 'volume is'`, `dumpsys package ${APP} | grep -m1 versionName`, `dumpsys media_session | grep -E 'package=|state=PlaybackState|description='`, `ip addr | grep link/ether`, `cat /proc/uptime`, `cat /sdcard/Android/data/${APP}/files/agora.json 2>/dev/null`].join(`; echo ${SEP}; `)], 9000);
      const p = String(so).split(SEP).map(x => x.trim());
      n.acesa = /=Awake/.test(p[0]); const f = (p[1] || '').match(/ ([\w.]+)\/[\w.$]+/); n.app = f ? { id: f[1], nome: nome(f[1]) } : null;
      const v = (p[2] || '').match(/volume is (\d+)(?: in range \[\d+\.\.(\d+)\])?/i); n.vol = v ? +v[1] : null; n.volMax = v?.[2] ? +v[2] : null;
      n.lumen = ((p[3] || '').match(/versionName=([\w.]+)/) || [])[1] || '';
      let pk = '', cur = null; for (const l of (p[4] || '').split('\n')) { let m; if ((m = l.match(/package=([\w.]+)/))) { pk = m[1]; cur = null; } else if ((m = l.match(/PlaybackState \{state=(?:\w+\()?(\d)/))) { const lig = parseFloat(p[6]) * 1000 || 0, ps = +(l.match(/[ {]position=(\d+)/) || [])[1], up = +(l.match(/updated=(\d+)/) || [])[1], ve = +(l.match(/speed=([\d.]+)/) || [])[1] || 1, vale = ps > 0 && ps < 864e5; cur = +m[1] === 3 || +m[1] === 2 ? { id: pk, app: nome(pk), toca: +m[1] === 3, ...(vale && { pos: Math.round(ps + (+m[1] === 3 && up && lig > up && lig - up < 864e5 ? (lig - up) * ve : 0)), em: Date.now() }) } : null; } else if (cur && !n.toca && (m = l.match(/description=(.*)$/))) { const t = m[1].split(', ').filter(x => x && x !== 'null'); if (t[0]) n.toca = { ...cur, titulo: t[0].slice(0, 120), sub: (t[1] || '').slice(0, 120) }; } }
      leLumen(n, p[7], parseFloat(p[6]) * 1000 || 0);
      const macs = [...(p[5] || '').matchAll(/link\/ether ([0-9a-f:]{17})/g)].map(m => m[1]).filter(m => m !== '02:00:00:00:00:00');
      if (macs.length && macs.join() !== conf.macs.join()) { conf.macs = macs; guarda(); }
      if (n.toca && !n.toca.toca && n.toca.id !== n.app?.id) n.toca = null; // pausado noutro app nao interessa
      if (n.lumen) fs.writeFileSync(path.join(PONTE, 'instalada'), n.lumen);
    }
    tv = n; tvEm = Date.now(); return n;
  })().finally(() => { tvIndo = null; });
}
function acordaPelaRede() { // Wake-on-LAN: so funciona se a TV aceitar
  for (const mac of conf.macs) { const m = Buffer.from(mac.replace(/:/g, ''), 'hex'), pk = Buffer.concat([Buffer.alloc(6, 255), ...Array(16).fill(m)]), s = dgram.createSocket('udp4'); s.on('error', () => s.close()); s.bind(() => { s.setBroadcast(true); const dest = tvIp().replace(/\d+$/, '255'); s.send(pk, 9, dest, () => s.send(pk, 9, '255.255.255.255', () => { try { s.close(); } catch {} })); }); }
}

// ---------- celular ----------
let bat = null, batEm = 0;
async function leMoto() {
  if (Date.now() - batEm > 30000) { batEm = Date.now(); const r = await roda('termux-battery-status', [], 6000); try { const j = JSON.parse(r.so); bat = { p: Math.round(j.percentage), t: Math.round(j.temperature * 10) / 10, carga: /CHARGING|FULL/.test(j.status) && !/DIS|NOT/.test(j.status) }; } catch { bat = null; } }
  const df = await roda('df', ['-k', CASA]), c = String(df.so).trim().split('\n').pop().split(/\s+/);
  const n = c.findIndex(x => /%$/.test(x));
  return { bat, livre: +c[n - 1] * 1024 || 0, total: +c[n - 3] * 1024 || 0, ligado: Math.round(os.uptime()), ponte: ponteViva(), versao: VERSAO };
}
const ponteViva = () => { const p = le(path.join(PONTE, 'pid')); if (!/^\d+$/.test(p)) return false; try { return fs.readFileSync(`/proc/${p}/cmdline`, 'utf8').includes('ponte.sh'); } catch { return false; } };

// ---------- versoes do Lumen ----------
let vers = [], versEm = 0;
async function leVersoes(forca) {
  if (!forca && Date.now() - versEm < 15 * 60000) return vers;
  versEm = Date.now();
  try {
    const r = await fetch(`${GH}/repos/${REPO}/releases?per_page=12`, { headers: { 'user-agent': 'HomeDesk' }, signal: AbortSignal.timeout(15000) }); if (!r.ok) throw 0;
    const l = (await r.json()).filter(x => !x.draft && !x.prerelease).map(x => { const a = (x.assets || []).find(y => /\.apk$/.test(y.name)), v = (x.tag_name.match(/^lumen-(\d+\.\d+\.\d+)$/) || [])[1]; return a && v && /^sha256:[0-9a-f]{64}$/.test(a.digest || '') && a.browser_download_url.startsWith(`${process.env.HD_DL || 'https://github.com'}/${REPO}/releases/download/`) ? { v, data: x.published_at, url: a.browser_download_url, sha: a.digest.slice(7), mb: Math.round(a.size / 1e6) } : null; }).filter(Boolean);
    const num = v => v.split('.').reduce((a, b) => a * 1000 + +b, 0); if (l.length) vers = l.sort((a, b) => num(b.v) - num(a.v));
  } catch { versEm = Date.now() - 13 * 60000; }
  return vers;
}

// ---------- tarefas demoradas e registro ----------
let job = null;
const LOG = path.join(DIR, 'registro.json'); let reg = []; try { reg = JSON.parse(le(LOG)); } catch {}
const anota = t => { reg.unshift({ em: Date.now(), t }); reg = reg.slice(0, 60); try { fs.writeFileSync(LOG, JSON.stringify(reg)); } catch {} };
function tarefa(texto, f) {
  if (job && !job.fim) throw 'Espera terminar: ' + job.texto;
  const j = job = { id: Date.now(), texto, fim: false, ok: false, res: '' };
  f(t => { j.texto = t; }).then(r => { j.ok = true; j.res = r; }, e => { j.res = typeof e === 'string' ? e : 'Deu erro: ' + (e?.message || e); }).then(() => { j.fim = true; anota(j.res); tvEm = 0; });
  return { job: j };
}
const ultima = s => String(s).trim().split('\n').pop().replace(/^\d\d\/\d\d \d\d:\d\d /, '');
async function trocaVersao(v, diz) {
  await leVersoes(); const x = vers.find(y => y.v === v); if (!x) throw 'Não achei essa versão.';
  if (await tvConecta() !== 'ok') throw 'A TV está desligada ou não aceitou.';
  if (v === vers[0].v) { diz(`Instalando a ${v}...`); const r = await roda('bash', [path.join(CASA, 'ponte.sh'), 'agora', 'pedido'], 900000); if (!r.ok) throw ultima(r.so + r.se) || 'Não consegui instalar.'; return ultima(r.so); }
  const trava = path.join(PONTE, 'trava'); if (le(trava)) { const p = le(trava); if (fs.existsSync(`/proc/${p}`)) throw 'A ponte está instalando agora. Tenta daqui a pouco.'; }
  fs.writeFileSync(trava, String(process.pid)); const apk = path.join(DIR, 'lumen.apk');
  try {
    diz(`Baixando a ${v}...`); const b = await roda('curl', ['-fsSL', '-m', '600', '-o', apk, x.url], 620000); if (!b.ok) throw 'Não consegui baixar essa versão.';
    if (crypto.createHash('sha256').update(fs.readFileSync(apk)).digest('hex') !== x.sha) throw 'O arquivo veio com defeito. Não instalei.';
    diz(`Instalando a ${v}...`); const segura = path.join(PONTE, 'segura'), antes = le(segura); fs.writeFileSync(segura, vers[0].v);
    const r = await adb(['install', '-r', '-d', apk], 300000), s = String(r.so) + r.se;
    if (!/Success/.test(s)) { antes ? fs.writeFileSync(segura, antes) : fs.rmSync(segura, { force: true }); throw /DOWNGRADE/.test(s) ? 'A TV não deixa voltar versão sem apagar o Lumen e os seus dados. Não mexi em nada.' : 'A TV recusou: ' + ultima(s).slice(0, 160); }
    fs.writeFileSync(path.join(PONTE, 'instalada'), v); return `Lumen ${v} na TV. A ponte não vai trocar até você pedir.`;
  } finally { fs.rmSync(apk, { force: true }); fs.rmSync(trava, { force: true }); }
}
async function tudoCerto(diz) {
  const r = [], p = (ok, t, d, a) => r.push({ ok, t, d, a });
  diz('Olhando a internet...'); versEm = 0; const l = await leVersoes(true), net1 = versEm > Date.now() - 60000 && l.length > 0;
  p(net1, 'Internet', net1 ? 'O Moto chega no GitHub' : 'O Moto não chegou no GitHub. Confere o Wi-Fi dele.');
  diz('Olhando a TV...'); const t = await leTv(true);
  p(t.estado === 'ok', 'TV', { ok: t.acesa ? 'Ligada e conectada' : 'Em espera, mas conectada', fora: 'Fora da rede. Liga ela ou, em Energia > Modo de espera, marca Cochilar.', recusou: 'Não autorizou o Moto. Olha a TV e aceita o aviso.', semip: 'O Moto ainda não sabe qual é a TV' }[t.estado], t.estado === 'ok' ? null : 'achar');
  if (t.estado === 'ok') { const nova = l[0] && t.lumen === l[0].v, seg = l[0] && le(path.join(PONTE, 'segura')) === l[0].v; p(!!t.lumen && (nova || seg || !l[0]), 'Lumen', t.lumen ? (nova ? `Na mais nova, ${t.lumen}` : `Está na ${t.lumen}${l[0] ? ', a mais nova é ' + l[0].v : ''}${seg ? ' (você escolheu assim)' : ''}`) : 'Não achei o Lumen na TV', t.lumen && (nova || seg || !l[0]) ? null : 'instalar'); }
  const m = await leMoto(); p(m.ponte, 'Ponte', m.ponte ? 'Ligada' : 'Está parada', m.ponte ? null : 'ponte');
  p(m.livre > 2e9, 'Espaço', `${(m.livre / 1e9).toFixed(0)} GB livres`);
  if (m.bat) { const mal = m.bat.t >= 45 || (m.bat.p < 20 && !m.bat.carga); p(!mal, 'Bateria', m.bat.t >= 45 ? `${m.bat.t} °C, quente demais. Tira da tomada.` : `${m.bat.p}%, ${m.bat.t} °C${m.bat.carga ? ', carregando' : ''}`); }
  else p(false, 'Bateria', 'Sem leitura. Falta o app Termux:API no Moto.');
  conf.exame = { em: Date.now(), r }; guarda(); const ruins = r.filter(x => !x.ok).length; return ruins ? `${ruins} ${ruins > 1 ? 'coisas precisam' : 'coisa precisa'} de atenção` : 'Tudo certo';
}

// ---------- timer da TV ----------
async function dormeTv() { if (await tvConecta() !== 'ok') return false; await adb(['shell', 'input keyevent 223'], 8000); tvEm = 0; return true; }
setInterval(async () => { if (conf.timer && Date.now() >= conf.timer) { conf.timer = 0; guarda(); const t = await leTv(true); if (t.estado === 'ok' && t.acesa) { await dormeTv(); anota('TV desligada pelo timer'); } } }, 5000).unref?.();

// ---------- a TV continua na rede? ----------
// Chama de minuto em minuto (isso tambem ajuda a TV a nao largar o Wi-Fi) e anota quando ela some ou volta.
const REDE = path.join(DIR, 'rede.json'); let rede = []; try { rede = JSON.parse(le(REDE)) || []; } catch {}
const chamaTv = async () => { const ip = tvIp(); if (!ip) return; let on = await aberta(ip, 5555, 2500); if (!on && rede[0]?.on) { await espera(8000); on = await aberta(ip, 5555, 2500); } if (rede[0]?.on !== on) { rede.unshift({ em: Date.now(), on }); rede = rede.slice(0, 30); try { fs.writeFileSync(REDE, JSON.stringify(rede)); } catch {} } };
setInterval(() => chamaTv().catch(() => {}), 60000); setTimeout(() => chamaTv().catch(() => {}), 3000);

// ---------- tela do proprio Moto ----------
// O Moto se liga nele mesmo pela Depuracao por Wi-Fi (127.0.0.1), pareada uma vez com o codigo do Android.
let mPorta = 0, mIndo = null, pedeDepura = 0, mTam = null;
const mId = () => '127.0.0.1:' + mPorta, mAdb = (a, ms, op) => roda('adb', ['-s', mId(), ...a], ms, op);
async function mOk() { return mPorta > 0 && (await roda('adb', ['-s', mId(), 'get-state'], 4000)).so.trim() === 'device'; }
async function mProcura() { // a porta muda sempre que o Android religa a depuracao
  const ps = []; if (conf.mTela?.porta) ps.push(conf.mTela.porta); for (let i = 30000; i < 50000; i++) if (i !== conf.mTela?.porta) ps.push(i);
  for (let i = 0; i < ps.length; i += 400) {
    const ab = (await Promise.all(ps.slice(i, i + 400).map(async q => (await aberta('127.0.0.1', q, 500)) ? q : 0))).filter(Boolean);
    for (const q of ab) { await roda('adb', ['connect', '127.0.0.1:' + q], 6000); mPorta = q; if (await mOk()) { conf.mTela = { ok: true, porta: q }; guarda(); return true; } await roda('adb', ['disconnect', '127.0.0.1:' + q], 3000); }
  }
  mPorta = 0; return false;
}
const mConecta = () => mIndo ||= (async () => {
  if (await mOk()) return true; if (await mProcura()) return true; if (!conf.mTela?.ok) return false;
  pedeDepura = Date.now() + 25000; for (let i = 0; i < 3; i++) { await espera(6000); if (await mProcura()) { pedeDepura = 0; return true; } } return false;
})().finally(() => { mIndo = null; });
const mPrecisa = async () => { if (!conf.mTela?.ok) throw 'Falta preparar a tela do Moto'; if (!await mConecta()) throw 'A Depuração por Wi-Fi do Moto está desligada. Liga ela no Moto.'; };
async function mPareia(b) {
  const porta = +b.porta, cod = String(b.codigo || ''); if (!(porta > 1023 && porta < 65536) || !/^\d{6}$/.test(cod)) throw 'Confere a porta e o código de 6 números';
  const r = await roda('adb', ['pair', '127.0.0.1:' + porta, cod], 20000), t = String(r.so) + r.se; if (!/Successfully paired/i.test(t)) throw 'O Android não aceitou. O código muda toda vez: abre a janela dele de novo e tenta com o novo.';
  conf.mTela = { ok: true, porta: 0 }; guarda(); if (!await mProcura()) throw 'Pareou, mas não consegui ligar. Deixa a Depuração por Wi-Fi ligada e abre esta aba de novo.';
  await mAdb(['shell', 'pm grant app.homedesk android.permission.WRITE_SECURE_SETTINGS'], 8000); // para o app religar a depuracao sozinho depois de reiniciar
  return { msg: 'Pronto! A tela do Moto está ligada.' };
}
const limpo = t => String(t || '').normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/[^\x20-\x7e]/g, '').slice(0, 200), paraInput = t => `input text '${t.replace(/'/g, `'\\''`).replace(/ /g, '%s')}'`;
async function mMexe(b) {
  await mPrecisa(); const [w, h] = mTam || [1080, 2400], n = (v, m) => Math.round(Math.min(1, Math.max(0, +v || 0)) * (m - 1)), T = { voltar: 4, inicio: 3, recentes: 187, energia: 26, apaga: 67, enter: 66 };
  if (b.t === 'toque') await mAdb(['shell', `input tap ${n(b.x, w)} ${n(b.y, h)}`], 8000);
  else if (b.t === 'arrasta') await mAdb(['shell', `input swipe ${n(b.x, w)} ${n(b.y, h)} ${n(b.x2, w)} ${n(b.y2, h)} ${Math.min(1500, Math.max(80, +b.ms || 250)) | 0}`], 9000);
  else if (b.t === 'escreve') { const t = limpo(b.texto); if (t.trim()) await mAdb(['shell', paraInput(t)], 12000); }
  else if (Object.hasOwn(T, b.t)) await mAdb(['shell', 'input keyevent ' + T[b.t]], 8000); else throw 'Não conheço esse comando';
  return {};
}

// ---------- terminal ----------
let pasta = CASA;
const terminal = cmd => new Promise(r => {
  const s = spawn('bash', ['-c', `cd "$HD_PASTA" 2>/dev/null; eval "$HD_CMD"; c=$?; printf '\\n${SEP}%s' "$PWD"; exit $c`], { env: { ...process.env, HD_PASTA: pasta, HD_CMD: cmd, TERM: 'dumb' }, detached: true, stdio: ['ignore', 'pipe', 'pipe'] });
  let o = '', fim = false; const junta = d => { if (o.length < 60000) o += d; }; s.stdout.on('data', junta); s.stderr.on('data', junta);
  const acaba = extra => { if (fim) return; fim = true; clearTimeout(t); const i = o.lastIndexOf('\n' + SEP); if (i >= 0) { const p = o.slice(i + 1 + SEP.length).split('\n')[0]; if (p) pasta = p; o = o.slice(0, i); } r({ saida: o.replace(/\x1b\[[0-9;?]*[A-Za-z]/g, '').trimEnd().slice(-30000) + extra, pasta: pasta.replace(CASA, '~') }); };
  const t = setTimeout(() => { try { process.kill(-s.pid, 'SIGKILL'); } catch {} acaba('\n[parei depois de 60 segundos]'); }, 60000);
  s.on('error', e => { o += e.message; acaba(''); }); s.on('close', () => acaba('')); s.on('exit', () => setTimeout(() => acaba(''), 400));
});

// ---------- painel de cabeceira ----------
const PAGINAS = { tv: [['rel', 0, 0, 5, 2], ['ago', 0, 2, 8, 2], ['ctl', 0, 4, 12, 2]], cab: [['rel', 0, 0, 5, 3], ['fut', 5, 0, 7, 3], ['tv', 0, 3, 4, 3], ['bot', 4, 3, 4, 3], ['ep', 8, 3, 4, 3]], jogo: [['fut', 0, 0, 8, 6], ['rel', 8, 0, 4, 2], ['tv', 8, 2, 4, 4]], noite: [['rel', 0, 0, 7, 4], ['sem', 0, 4, 7, 2], ['mot', 8, 0, 4, 2], ['bot', 8, 2, 4, 4]] };
const BLOCOS = ['rel', 'fut', 'ago', 'ctl', 'tv', 'bot', 'sem', 'mot', 'rec', 'ep'], CAB_ANTIGA = JSON.stringify([['rel', 0, 0, 5, 3], ['fut', 5, 0, 7, 3], ['tv', 0, 3, 4, 3], ['bot', 4, 3, 4, 3], ['sem', 8, 3, 4, 3]]);
const PADRAO = { jeito: 0, toca: true, avisos: true, clima: true, noite: true, apaga: '23:00', acende: '07:00', brilho: 25, toque: false, vira: false, cidade: '', ponto: null, paginas: PAGINAS, auto: true, fixa: 'cab', botoes: true, recado: '', times: ['874', '83', '364'], gol: true, madruga: 'fraco', torcida: false, spoiler: false };
const pcfg = () => { const c = { ...PADRAO, ...(conf.painel || {}) }; c.paginas = { ...PAGINAS, ...c.paginas }; if (JSON.stringify(c.paginas.cab) === CAB_ANTIGA) c.paginas.cab = PAGINAS.cab; c.meus = Object.keys(c.pgs || {}); c.pgs = { ...PGS, ...c.pgs }; return c; };
// Grade nova: 24 x 12. Pagina que ele montou fica exatamente como ele deixou; as outras o app arruma.
const dobra = l => l.map(o => [o[0], ...o.slice(1).map(v => v * 2)]), PGS = Object.fromEntries(Object.entries(PAGINAS).map(([k, l]) => [k, dobra(l)]));
if (conf.painel && !conf.painel.pgs) { const velhas = conf.painel.paginas || {}; conf.painel.pgs = {}; for (const k in PAGINAS) { const t = JSON.stringify(velhas[k]); if (velhas[k]?.length && t !== JSON.stringify(PAGINAS[k]) && t !== CAB_ANTIGA) conf.painel.pgs[k] = dobra(velhas[k]); } delete conf.painel.paginas; guarda(); }
const arrumaPagina = l => { if (!Array.isArray(l)) return null; const o = [], tem = new Set(); for (const w of l.slice(0, 12)) { if (!Array.isArray(w) || !BLOCOS.includes(w[0]) || tem.has(w[0])) return null; const [, x, y, a, b] = w; if (![x, y, a, b].every(Number.isInteger) || x < 0 || y < 0 || a < 3 || b < 2 || x + a > 24 || y + b > 12) return null; if (o.some(q => x < q[1] + q[3] && q[1] < x + a && y < q[2] + q[4] && q[2] < y + b)) return null; tem.add(w[0]); o.push([w[0], x, y, a, b]); } return o; };
let visto = { em: 0, w: 873, h: 393 }, mira = 0, sair = 0;
let tempo = null, tempoEm = 0, tempoIndo = false;
async function buscaTempo() { // Open-Meteo, sem chave
  const l = conf.lugar; if (!l || tempoIndo || Date.now() - tempoEm < (tempo ? 3600e3 : 300e3)) return; tempoIndo = true; tempoEm = Date.now();
  try { const j = await (await fetch(`${process.env.HD_METEO || 'https://api.open-meteo.com'}/v1/forecast?latitude=${l.lat}&longitude=${l.lon}&current=temperature_2m,weather_code&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&timezone=auto&forecast_days=6`, { signal: AbortSignal.timeout(12000) })).json(), d = j.daily;
    tempo = { agora: Math.round(j.current.temperature_2m), cod: j.current.weather_code, dias: d.time.map((dia, i) => ({ dia, max: Math.round(d.temperature_2m_max[i]), min: Math.round(d.temperature_2m_min[i]), chuva: d.precipitation_probability_max[i], cod: d.weather_code[i] })) };
  } catch {} tempoIndo = false;
}
async function achaCidade(nome) {
  const j = await (await fetch(`${process.env.HD_GEO || 'https://geocoding-api.open-meteo.com'}/v1/search?name=${encodeURIComponent(nome)}&count=1&language=pt&countryCode=BR`, { signal: AbortSignal.timeout(12000) }).catch(() => { throw 'Não consegui procurar a cidade agora'; })).json(), x = j.results?.[0];
  if (!x) throw 'Não achei essa cidade'; conf.lugar = { lat: x.latitude, lon: x.longitude }; tempo = null; tempoEm = 0; return x.admin1 ? `${x.name}, ${x.admin1}` : x.name;
}
async function mudaPainel(b) {
  const c = pcfg(), m = b.muda || {};
  for (const k of ['toca', 'avisos', 'clima', 'noite', 'toque', 'auto', 'botoes', 'gol', 'torcida', 'spoiler']) if (typeof m[k] === 'boolean') c[k] = m[k];
  if ([0, 1, 2].includes(m.jeito)) c.jeito = m.jeito;
  if (['fraco', 'cheio', 'nada'].includes(m.madruga)) c.madruga = m.madruga;
  if (Object.hasOwn(PAGINAS, m.fixa || '')) c.fixa = m.fixa;
  if (typeof m.recado === 'string') c.recado = m.recado.replace(/\s+/g, ' ').trim().slice(0, 120);
  if (Array.isArray(m.times)) c.times = PADRAO.times.filter(t => m.times.includes(t));
  const pgs = { ...(conf.painel?.pgs || {}) }; if (m.pgs && typeof m.pgs === 'object') for (const k in PGS) if (Object.hasOwn(m.pgs, k)) { if (m.pgs[k] === null) { delete pgs[k]; continue; } const l = arrumaPagina(m.pgs[k]); if (!l) throw 'Não consegui guardar essa arrumação'; pgs[k] = l; }
  if (m.paginas) throw 'Atualiza o aplicativo HomeDesk para montar o painel';
  if (Object.hasOwn(PGS, b.ver || '')) ver = { k: b.ver, ate: Date.now() + 25000 };
  for (const k of ['apaga', 'acende']) if (/^([01]\d|2[0-3]):[0-5]\d$/.test(m[k] || '')) c[k] = m[k];
  if (+m.brilho >= 1 && +m.brilho <= 100) c.brilho = Math.round(+m.brilho);
  if (typeof m.vira === 'boolean' && m.vira !== c.vira) { c.vira = m.vira; if (c.ponto) c.ponto = { ...c.ponto, x: 1 - c.ponto.x, y: 1 - c.ponto.y }; }
  if (m.ponto === null) c.ponto = null; else if (m.ponto) { const n = v => Math.min(1, Math.max(0, +v || 0)); c.ponto = { x: n(m.ponto.x), y: n(m.ponto.y), r: Math.min(.3, Math.max(.01, +m.ponto.r || .05)) }; mira = Date.now() + 20000; }
  if (typeof m.cidade === 'string') { const t = m.cidade.trim().slice(0, 60); if (t) c.cidade = await achaCidade(t); else { c.cidade = ''; conf.lugar = null; tempo = null; } }
  if (m.times) agendaEm = 0; delete c.paginas; delete c.meus; c.pgs = pgs; conf.painel = c; guarda(); return { painel: painelInfo() };
}
const continua = () => { const c = conf.continua; if (!c) return null; const { url, ...r } = c; return r; };
const painelInfo = () => ({ cfg: pcfg(), ligado: Date.now() - visto.em < 20000, w: visto.w, h: visto.h, tempo, jogo: jogoAgora(), lances: lancesAgora(), continua: continua() });

// ---------- futebol ao vivo (placar publico da ESPN) ----------
const ESPN = process.env.HD_ESPN || 'https://site.api.espn.com', ESCUDO = process.env.HD_ESCUDO || 'https://a.espncdn.com';
let agenda = conf.agenda || [], agendaEm = 0, agendaIndo = false, fotos = [], lances = [], golN = Date.now(), vivoEm = 0, vivoIndo = false; // fotos: placar de cada instante, para o Sem spoiler poder atrasar
const pegaJson = async u => { const r = await fetch(u, { headers: { 'user-agent': 'Mozilla/5.0 HomeDesk' }, signal: AbortSignal.timeout(15000) }); if (!r.ok) throw 'placar ' + r.status; return r.json(); };
const ladoDe = c => ({ id: String(c.team?.id || c.id || ''), nome: String(c.team?.shortDisplayName || c.team?.displayName || '').slice(0, 40), sigla: String(c.team?.abbreviation || '').slice(0, 4), cor: /^[0-9a-f]{6}$/i.test(c.team?.color || '') ? c.team.color : '', casa: c.homeAway === 'home' });
async function buscaAgenda() {
  if (agendaIndo || Date.now() - agendaEm < 3 * 3600e3) return; agendaIndo = true; agendaEm = Date.now(); const o = []; let ruim = false;
  for (const t of pcfg().times) try {
    const j = await pegaJson(`${ESPN}/apis/site/v2/sports/soccer/all/teams/${t}/schedule?fixture=true`);
    for (const e of (j.events || []).slice(0, 4)) { const c = e.competitions?.[0], l = (c?.competitors || []).map(ladoDe), em = Date.parse(e.date), liga = e.league?.slug; if (l.length === 2 && em > Date.now() - 4 * 3600e3 && /^[a-z0-9._-]{2,40}$/i.test(liga || '') && /^\d+$/.test(e.id)) o.push({ id: e.id, em, liga, meu: t, lados: l, camp: String(e.league.name || '').slice(0, 40) }); }
  } catch { ruim = true; o.push(...agenda.filter(x => x.meu === t)); }
  if (ruim) agendaEm = Date.now() - 2.8 * 3600e3; // tenta de novo em uns 12 minutos
  const vivo = agenda.find(x => x.id === fotos.at(-1)?.j.id && fotos.at(-1).j.fase !== 'fim'); if (vivo && !o.some(x => x.id === vivo.id)) o.push(vivo);
  agenda = o.sort((a, b) => a.em - b.em).filter((x, i, l) => l.findIndex(y => y.id === x.id) === i); conf.agenda = agenda; guarda(); agendaIndo = false;
}
const diaNY = t => new Intl.DateTimeFormat('en-CA', { timeZone: 'America/New_York', year: 'numeric', month: '2-digit', day: '2-digit' }).format(t).replace(/\D/g, '');
function leJogo(e, x) {
  const c = e.competitions?.[0], st = c?.status || e.status || {}, nt = st.type?.name || '', l = (c?.competitors || []).map(k => ({ ...ladoDe(k), gols: parseInt(k.score, 10) || 0 })); if (l.length !== 2) return null;
  const meu = l.find(k => k.id === x.meu) || l[0], ele = l.find(k => k !== meu), fase = st.type?.state === 'post' ? (/POSTPON|CANCEL|ABANDON/.test(nt) ? 'adiado' : 'fim') : st.type?.state === 'pre' ? 'antes' : /HALF_?TIME/.test(nt) ? 'intervalo' : 'jogando';
  const det = (c.details || []).map(d => ({ gol: !!d.scoringPlay && !d.shootout, verm: !!d.redCard, contra: !!d.ownGoal, pen: !!d.penaltyKick, time: String(d.team?.id || ''), min: String(d.clock?.displayValue || '').slice(0, 8), quem: String(d.athletesInvolved?.[0]?.shortName || d.athletesInvolved?.[0]?.displayName || '').slice(0, 40) }));
  return { id: x.id, em: x.em, camp: x.camp, meu, ele, fase, min: String(st.displayClock || '').slice(0, 8), det };
}
const lance = (tipo, j, extra = {}) => { lances.push({ id: ++golN, em: Date.now(), tipo, meu: j.meu, ele: j.ele, min: j.min, quem: '', jogo: j.id, ...extra }); lances = lances.slice(-30); };
function compara(a, b) { // o que mudou entre duas fotos do mesmo jogo
  if (a.fase === 'antes' && b.fase === 'jogando') lance('inicio', b);
  for (const [k, tipo] of [['meu', 'gol'], ['ele', 'contra']]) {
    const d = b[k].gols - a[k].gols; if (d > 0) { const n = b.det.filter(x => x.gol && x.time === b[k].id).length === b[k].gols ? b.det.filter(x => x.gol && x.time === b[k].id).at(-1) : null; lance(tipo, b, { min: n?.min || b.min, quem: n?.quem || '', pen: !!n?.pen, golc: !!n?.contra, falta: !n }); }
    if (d < 0) lance('anulado', b, { de: k });
    const va = a.det.filter(x => x.verm && x.time === a[k].id).length, vb = b.det.filter(x => x.verm && x.time === b[k].id); if (vb.length > va) lance('vermelho', b, { de: k, quem: vb.at(-1).quem, min: vb.at(-1).min, com: 11 - vb.length });
  }
  if (a.fase === 'jogando' && b.fase === 'intervalo') lance('intervalo', b);
  if (a.fase !== 'fim' && a.fase !== 'antes' && b.fase === 'fim') lance('fim', b);
  // o nome de quem marcou costuma chegar depois do gol
  for (const l of lances) if (l.falta && l.jogo === b.id) { const k = l.tipo === 'gol' ? 'meu' : 'ele', n = b.det.filter(x => x.gol && x.time === b[k].id)[l[k].gols - 1]; if (n) { l.quem = n.quem; l.min = n.min || l.min; l.pen = n.pen; l.golc = n.contra; l.falta = false; } }
}
async function olhaJogo() {
  if (!pcfg().times.length) return; await buscaAgenda().catch(() => { agendaIndo = false; }); const ag = Date.now(), ul = fotos.at(-1)?.j, x = agenda.find(a => a.id === ul?.id && ul.fase !== 'fim' && ul.fase !== 'adiado' && ag < a.em + 4 * 3600e3) || agenda.find(a => pcfg().times.includes(a.meu) && ag > a.em - 12 * 60000 && ag < a.em + 3 * 3600e3 && !(ul?.id === a.id && (ul.fase === 'fim' || ul.fase === 'adiado')));
  if (!x || vivoIndo || ag - vivoEm < (ul?.id === x.id && ul.fase === 'antes' && ag < x.em - 60000 ? 60000 : 18000)) return; vivoIndo = true; vivoEm = ag;
  try { const j = await pegaJson(`${ESPN}/apis/site/v2/sports/soccer/${x.liga}/scoreboard?dates=${diaNY(x.em)}`), e = (j.events || []).find(q => String(q.id) === x.id), n = e && leJogo(e, x);
    if (n) { if (ul?.id === n.id) compara(ul, n); fotos.push({ t: Date.now(), j: n }); fotos = fotos.slice(-40); }
  } catch {} vivoIndo = false;
}
setInterval(() => olhaJogo().catch(() => { vivoIndo = false; }), 5000); setTimeout(() => olhaJogo().catch(() => {}), 1500);
const atraso = () => pcfg().spoiler ? 120000 : 0;
function jogoAgora() { // o jogo que o painel mostra: o de agora, o que acabou ha pouco ou o proximo
  const ts = pcfg().times, lim = Date.now() - atraso(), f = [...fotos].reverse().find(x => x.t <= lim && ts.includes(x.j.meu.id)), px = agenda.find(a => ts.includes(a.meu) && a.id !== f?.j.id && (a.em > Date.now() || (!f && fotos.at(-1)?.j.id === a.id))); // sem foto antiga ainda (Sem spoiler ligado agora): mostra so o horario
  if (f && !(f.j.fase === 'fim' && (Date.now() - f.t > 6 * 3600e3 || (px && px.em - Date.now() < 2 * 3600e3))) && f.j.fase !== 'adiado') { const { det, ...j } = f.j; return { ...j, t: f.t }; }
  if (!px) return null; const meu = px.lados.find(l => l.id === px.meu) || px.lados[0]; return { id: px.id, em: px.em, camp: px.camp, meu, ele: px.lados.find(l => l !== meu), fase: 'antes', min: '' };
}
const lancesAgora = () => { const z = atraso(), ts = pcfg().times; return pcfg().gol ? lances.filter(l => l.teste || ts.includes(l.meu.id)).map(l => ({ ...l, em: l.em + (l.teste ? 0 : z) })).filter(l => l.em <= Date.now() && l.em > Date.now() - 90000) : []; };
async function escudo(id) { // guarda no Moto depois da primeira vez
  const d = path.join(DIR, 'escudos'), f = path.join(d, id + '.png'); try { return fs.readFileSync(f); } catch {}
  const r = await fetch(`${ESCUDO}/i/teamlogos/soccer/500/${id}.png`, { signal: AbortSignal.timeout(12000) }); if (!r.ok) throw 'Sem escudo'; const b = Buffer.from(await r.arrayBuffer()); if (b.length > 800000 || b.length < 100 || b.readUInt32BE(0) !== 0x89504e47) throw 'Sem escudo'; fs.mkdirSync(d, { recursive: true }); fs.writeFileSync(f, b); return b;
}
let abrir = 0, ver = { k: '', ate: 0 };
async function abrePainel() {
  if (Date.now() - visto.em < 15000) return { msg: 'O painel já está aberto no Moto' }; abrir = Date.now(); sair = 0;
  if (conf.mTela?.ok && await mOk()) await mAdb(['shell', 'am broadcast -n app.homedesk/.Ligou -a app.homedesk.PAINEL'], 8000); else await roda('am', ['broadcast', '-n', 'app.homedesk/.Ligou', '-a', 'app.homedesk.PAINEL'], 12000);
  for (let i = 0; i < 14; i++) { await espera(1000); if (visto.em > abrir) return { msg: 'Painel aberto no Moto' }; } throw 'O painel não abriu. No Moto, abre o HomeDesk e toca em Virar painel. Lá também dá para deixar ele abrir sozinho.';
}
function testaLance(b) {
  const T = ['gol', 'contra', 'vermelho', 'inicio', 'intervalo', 'fim', 'anulado'], tipo = T.includes(b.tipo) ? b.tipo : 'gol', p = jogoAgora(), id = pcfg().times.includes(b.time) ? b.time : p?.meu.id || pcfg().times[0] || '874', ele = p?.ele && p.meu.id === id ? p.ele : { id: '', nome: 'Adversário', sigla: 'ADV', cor: '' }, N = { 874: ['Corinthians', 'COR'], 83: ['Barcelona', 'BAR'], 364: ['Liverpool', 'LIV'] }[id];
  lance(tipo, { id: 'teste', meu: { id, nome: N[0], sigla: N[1], gols: tipo === 'inicio' ? 0 : 2 }, ele: { ...ele, gols: tipo === 'inicio' ? 0 : 1 }, min: tipo === 'inicio' ? "1'" : "65'" }, { teste: true, de: 'ele', com: 10, quem: tipo === 'gol' ? 'Teste' : '' }); return { msg: Date.now() - visto.em < 20000 ? 'Olha o Moto!' : 'O painel está fechado no Moto', lance: lances.at(-1) };
}
async function painelDados(papel) {
  const t = await leTv(), m = await leMoto(), l = await leVersoes(), c = pcfg(); if (c.clima) buscaTempo();
  const nova = l[0] && t.lumen && l[0].v !== t.lumen && le(path.join(PONTE, 'segura')) !== l[0].v ? l[0].v : '';
  return { papel, cfg: c, tv: { ok: t.estado === 'ok', acesa: t.estado === 'ok' && !!t.acesa, app: t.app?.nome || '', toca: t.toca || null, vol: t.vol ?? null }, bat: m.bat, ponte: m.ponte, nova, timer: conf.timer || 0, job: job && !job.fim ? job.texto : '', tempo, mira: Date.now() < mira, sair, ver: Date.now() < ver.ate ? ver.k : '', continua: continua(), jogo: jogoAgora(), lances: lancesAgora(), depura: Date.now() < pedeDepura, agora: Date.now() };
}

// ---------- acoes ----------
const TECLA = { cima: 19, baixo: 20, esquerda: 21, direita: 22, ok: 23, voltar: 4, inicio: 3, menu: 82, mais: 24, menos: 25, mudo: 164, toca: 85, recua: 89, avanca: 90, proximo: 87, anterior: 88 };
const precisaTv = async () => { const e = await tvConecta(); if (e !== 'ok') throw e === 'recusou' ? 'A TV não autorizou o Moto. Olha a TV e aceita o aviso.' : 'A TV não respondeu. Ela pode estar desligada.'; };
const DA_TV = {
  tecla: async b => { const k = TECLA[b.t]; if (!k) throw 'Tecla desconhecida'; if (!shell || Date.now() - tvEm > 60000) await precisaTv(); manda('input keyevent ' + k); return {}; },
  escreve: async b => { const t = String(b.t || '').normalize('NFD').replace(/[\u0300-\u036f]/g, '').replace(/[^\x20-\x7e]/g, '').slice(0, 200); if (!t.trim()) throw 'Escreve alguma coisa'; await precisaTv(); await adb(['shell', `input text '${t.replace(/'/g, `'\\''`).replace(/ /g, '%s')}'`], 15000); return {}; },
  energia: async b => {
    if (b.liga === 'troca') { const t = await leTv(true); b.liga = !(t.estado === 'ok' && t.acesa); }
    if (b.liga && b.ir && await tvConecta() !== 'ok') { acordaPelaRede(); await espera(2500); if (await tvConecta() !== 'ok') return { ir: true, acesa: false }; } // o celular manda o infravermelho
    if (!b.liga) { if (!await dormeTv()) throw 'A TV já não responde. Deve estar desligada.'; conf.timer = 0; guarda(); anota('TV desligada'); return { msg: 'TV desligada', acesa: false }; }
    let e = await tvConecta(); if (e !== 'ok') { if (!conf.macs.length) throw 'A TV sumiu da rede. Liga no controle uma vez.'; for (let i = 0; i < 6 && e !== 'ok'; i++) { acordaPelaRede(); await espera(2000); e = await tvConecta(); } }
    if (e !== 'ok') throw 'Não consegui acordar a TV pela rede. Liga no controle.'; await adb(['shell', 'input keyevent 224'], 8000); tvEm = 0; anota('TV ligada'); return { msg: 'TV ligada', acesa: true };
  },
  timer: async b => { const m = +b.min; if (!(m >= 0 && m <= 600)) throw 'Tempo inválido'; conf.timer = m ? Date.now() + m * 60000 : 0; guarda(); return { msg: m ? `A TV desliga em ${m} min` : 'Timer desligado' }; },
  apps: async () => { await precisaTv(); const { so } = await adb(['shell', 'cmd package query-activities --brief -a android.intent.action.MAIN -c android.intent.category.LEANBACK_LAUNCHER'], 12000); const ids = [...new Set([...String(so).matchAll(/^\s*([\w.]+)\/[\w.$]+\s*$/gm)].map(m => m[1]))]; conf.apps = ids.map(id => ({ id, nome: nome(id) })).sort((a, b) => (b.id === APP) - (a.id === APP) || (!!NOMES[b.id]) - (!!NOMES[a.id]) || a.nome.localeCompare(b.nome)); guarda(); return { apps: conf.apps }; },
  abre: async b => { const a = (conf.apps || []).find(x => x.id === b.id); if (!a) throw 'Não achei esse app na TV'; await precisaTv(); await adb(['shell', `input keyevent 224; monkey -p ${a.id} -c android.intent.category.LEANBACK_LAUNCHER 1`], 15000); tvEm = 0; return { msg: `Abrindo ${a.nome}` }; },
};
const DO_DONO = {
  painel: mudaPainel, pareia: mPareia, mexe: mMexe,
  abrepainel: abrePainel, testalance: async b => testaLance(b),
  fechapainel: async () => { sair = Date.now(); return { msg: 'Fechando o painel no Moto' }; },
  boanoite: async () => { conf.timer = 0; guarda(); const foi = await dormeTv(); anota('Boa noite'); const l = await leVersoes(), t = await leTv(true); if (foi && t.estado === 'ok' && l[0] && t.lumen && t.lumen !== l[0].v && le(path.join(PONTE, 'segura')) !== l[0].v) { try { tarefa('Instalando o Lumen novo...', d => trocaVersao(l[0].v, d)); return { msg: 'TV desligada. Aproveitei para instalar o Lumen novo.' }; } catch {} } return { msg: foi ? 'TV desligada. Boa noite!' : 'A TV já estava desligada. Boa noite!' }; },
  exame: async () => tarefa('Conferindo...', tudoCerto),
  versao: async b => tarefa('Preparando...', d => trocaVersao(String(b.v), d)),
  depois: async b => { const v = String(b.v); if (!vers.some(x => x.v === v)) throw 'Versão desconhecida'; conf.adiou = v; guarda(); return { msg: 'Combinado. Instalo quando você sair do Lumen.' }; },
  achar: async () => tarefa('Procurando a TV na rede...', async () => { const r = await roda('bash', [path.join(CASA, 'ponte.sh'), 'achar'], 120000); if (!r.ok) throw ultima(r.so) || 'Não achei a TV'; return ultima(r.so); }),
  ponte: async () => tarefa('Reiniciando a ponte...', async () => { await roda('bash', [path.join(CASA, 'ponte.sh'), 'parar']); const s = fs.openSync(path.join(CASA, 'ponte.log'), 'a'); spawn('bash', [path.join(CASA, 'ponte.sh'), 'ligar'], { detached: true, stdio: ['ignore', s, s] }).unref(); fs.closeSync(s); await espera(1500); if (!ponteViva()) throw 'A ponte não ligou. Olha o registro dela.'; return 'Ponte ligada'; }),
  melhorar: async () => tarefa('Atualizando o HomeDesk...', async () => { const r = await roda('bash', [path.join(AQUI, 'homedesk.sh'), 'baixar'], 180000); if (!r.ok) throw ultima(r.so + r.se) || 'Não consegui atualizar'; setTimeout(() => process.exit(0), 2500); return ultima(r.so); }),
};
async function estado(papel) {
  const t = await leTv(), base = { papel, tv: t, timer: conf.timer || 0, apps: conf.apps || [], agora: Date.now() };
  if (papel !== 'dono') return base;
  const l = await leVersoes(), nova = l[0] && t.lumen && l[0].v !== t.lumen && le(path.join(PONTE, 'segura')) !== l[0].v ? l[0].v : '';
  return { ...base, moto: await leMoto(), versoes: l.slice(0, 5).map(({ v, data, mb }) => ({ v, data, mb })), nova, adiou: conf.adiou === nova && !!nova, job, exame: conf.exame || null, reg: reg.slice(0, 12), ponteLog: le(path.join(CASA, 'ponte.log')).split('\n').slice(-12), pasta: pasta.replace(CASA, '~'), painel: painelInfo(), mTela: { ok: !!conf.mTela?.ok }, rede: rede.slice(0, 8), abrir };
}

// ---------- porta de entrada ----------
const daqui = ip => { ip = ip.replace(/^::ffff:/, ''); return ip === '::1' || /^(127\.|10\.|192\.168\.|172\.(1[6-9]|2\d|3[01])\.|169\.254\.)/.test(ip) || /^f[cde]/i.test(ip); };
const erros = new Map();
const freio = ip => { const e = erros.get(ip); return e && e.n >= 5 && Date.now() < e.ate ? Math.ceil((e.ate - Date.now()) / 1000) : 0; };
const papelDe = q => { const t = (q.headers.cookie || '').match(/(?:^|; )hd=([0-9a-f]{64})/); const s = t && conf.sessoes[hash(t[1])]; return s && s.ate > Date.now() ? s.papel : null; };
const corpo = q => new Promise((ok, no) => { let s = ''; q.on('data', d => { s += d; if (s.length > 20000) { no('Grande demais'); q.destroy(); } }); q.on('end', () => { try { ok(JSON.parse(s || '{}') || {}); } catch { no('Pedido inválido'); } }); q.on('error', no); });
const ARQ = { '/': ['tela.html', 'text/html; charset=utf-8'], '/app.js': ['app.js', 'text/javascript; charset=utf-8'], '/icone.png': ['icone.png', 'image/png'], '/manifest.json': ['manifest.json', 'application/manifest+json'] };
const srv = http.createServer(async (q, r) => {
  const manda2 = (c, o, h = {}) => { r.writeHead(c, { 'content-type': 'application/json', 'cache-control': 'no-store', ...h }); r.end(JSON.stringify(o)); };
  try {
    r.setHeader('x-content-type-options', 'nosniff'); r.setHeader('x-frame-options', 'DENY'); r.setHeader('referrer-policy', 'no-referrer');
    r.setHeader('content-security-policy', "default-src 'none'; script-src 'self'; style-src 'unsafe-inline' https://fonts.googleapis.com; font-src https://fonts.gstatic.com; img-src 'self' blob: data:; connect-src 'self'; manifest-src 'self'; form-action 'none'; base-uri 'none'; frame-ancestors 'none'");
    const ip = q.socket.remoteAddress || '', host = (q.headers.host || '').replace(/:\d+$/, ''), url = (q.url || '/').split('?')[0];
    if (!daqui(ip) || !(host === 'localhost' || (net.isIP(host) && daqui(host)))) return manda2(403, { erro: 'Só funciona no Wi-Fi de casa' });
    if (url === '/api/oi') return manda2(200, { app: 'homedesk', id: conf.id, versao: VERSAO }); // o app usa para achar o Moto na rede
    if (q.method === 'GET' && ARQ[url]) { const [f, t] = ARQ[url]; const d = fs.readFileSync(path.join(AQUI, f)); r.writeHead(200, { 'content-type': t, 'cache-control': 'no-cache' }); return r.end(d); }
    if (!url.startsWith('/api/')) return manda2(404, { erro: 'Não existe' });
    if (q.headers['x-homedesk'] !== '1') return manda2(403, { erro: 'Pedido recusado' }); // outro site nao consegue mandar este cabecalho
    if (url === '/api/entrar' && q.method === 'POST') {
      const f = freio(ip); if (f) return manda2(429, { erro: `Muitas tentativas. Espera ${f} segundos.` });
      const s = String((await corpo(q)).senha || '').slice(0, 200), papel = confere(s, conf.dono) ? 'dono' : confere(s, conf.tv) ? 'tv' : null;
      if (!papel) { const e = erros.get(ip) || { n: 0 }; e.n++; e.ate = Date.now() + 60000 * Math.max(1, e.n - 4); erros.set(ip, e); return manda2(401, { erro: 'Senha errada' }); }
      erros.delete(ip); const t = crypto.randomBytes(32).toString('hex'); for (const k in conf.sessoes) if (conf.sessoes[k].ate < Date.now()) delete conf.sessoes[k];
      conf.sessoes[hash(t)] = { papel, ate: Date.now() + 180 * 864e5 }; guarda(); return manda2(200, { papel }, { 'set-cookie': `hd=${t}; HttpOnly; SameSite=Strict; Path=/; Max-Age=${180 * 86400}` });
    }
    const papel = papelDe(q); if (!papel) return manda2(401, { erro: 'Entra de novo' });
    if (url === '/api/estado') return manda2(200, await estado(papel));
    if (url === '/api/avisos') { const t = await leTv(), o = { papel, acesa: t.estado === 'ok' && !!t.acesa }; if (papel === 'dono') { const m = await leMoto(); Object.assign(o, { bat: m.bat, ponte: m.ponte, lumen: t.lumen || '' }); } return manda2(200, o); }
    if (url === '/api/painel') { const z = (q.url.split('?t=')[1] || '').match(/^(\d{2,5})x(\d{2,5})$/); if (z) visto = { em: Date.now(), w: +z[1], h: +z[2] }; return manda2(200, await painelDados(papel)); }
    if (url === '/api/arte') { const h = (q.url.split('?')[1] || '').match(/^[0-9a-f]{20}$/)?.[0], d = h && await pegaArte(h).catch(() => null); if (!d) return manda2(404, { erro: 'Sem capa' }); r.writeHead(200, { 'content-type': tipoDe(d), 'cache-control': 'max-age=604800' }); return r.end(d); }
    if (url === '/api/escudo') { const id = (q.url.split('?')[1] || '').match(/^\d{1,8}$/)?.[0]; if (!id) return manda2(404, { erro: 'Não existe' }); const d = await escudo(id).catch(() => null); if (!d) return manda2(404, { erro: 'Sem escudo' }); r.writeHead(200, { 'content-type': 'image/png', 'cache-control': 'max-age=604800' }); return r.end(d); }
    if (url === '/api/mototela') { if (papel !== 'dono') return manda2(403, { erro: 'Só o dono vê a tela do Moto' }); await mPrecisa(); const p = await mAdb(['exec-out', 'screencap', '-p'], 12000, { encoding: 'buffer' }); if (!p.ok || p.so.length < 100 || p.so.readUInt32BE(0) !== 0x89504e47) throw 'O Moto não mandou a imagem'; mTam = [p.so.readUInt32BE(16), p.so.readUInt32BE(20)]; r.writeHead(200, { 'content-type': 'image/png', 'cache-control': 'no-store' }); return r.end(p.so); }
    if (url === '/api/tela') { await precisaTv(); const p = await adb(['exec-out', 'screencap', '-p'], 12000, { encoding: 'buffer' }); if (!p.ok || p.so.length < 1000 || p.so.readUInt32BE(0) !== 0x89504e47) throw 'A TV não mandou a imagem'; r.writeHead(200, { 'content-type': 'image/png', 'cache-control': 'no-store' }); return r.end(p.so); }
    if (q.method !== 'POST') return manda2(405, { erro: 'Use POST' });
    const b = await corpo(q);
    if (url === '/api/sair') { const t = (q.headers.cookie || '').match(/hd=([0-9a-f]{64})/); if (t) delete conf.sessoes[hash(t[1])]; guarda(); return manda2(200, {}, { 'set-cookie': 'hd=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0' }); }
    if (url === '/api/terminal') { if (papel !== 'dono') return manda2(403, { erro: 'Só o dono usa o terminal' }); const c = String(b.cmd || '').slice(0, 4000); if (!c.trim()) throw 'Digita um comando'; return manda2(200, await terminal(c)); }
    if (url === '/api/acao') { const f = Object.hasOwn(DA_TV, b.a) ? DA_TV[b.a] : papel === 'dono' && Object.hasOwn(DO_DONO, b.a) ? DO_DONO[b.a] : null; if (!f) return manda2(403, { erro: 'Isso não está liberado para você' }); return manda2(200, await f(b)); }
    manda2(404, { erro: 'Não existe' });
  } catch (e) { if (typeof e !== 'string') console.error(e); if (!r.headersSent) manda2(400, { erro: typeof e === 'string' ? e : 'Deu um erro aqui no Moto' }); else r.end(); }
});
if (!conf.dono) { console.log('Falta criar a senha: node servidor.js senha'); process.exit(3); }
srv.on('error', e => { console.log('Nao consegui ligar: ' + e.message); process.exit(4); });
guarda();
srv.listen(PORTA, '0.0.0.0', () => { fs.writeFileSync(path.join(DIR, 'pid'), String(process.pid)); console.log(`${new Date().toLocaleString('pt-BR')} HomeDesk ${VERSAO} ligado na porta ${PORTA}`); });
