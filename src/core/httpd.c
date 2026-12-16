#include "core/httpd.h"
#include "core/store.h"
#include "core/app.h"
#include "core/i18n.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <poll.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0   /* the Mac: SO_NOSIGPIPE on each socket instead */
#endif
#define IDLE_SEC (15 * 60)
#define MAX_REQ 8192     /* a request line and its headers; anything longer is not one of ours */
#define MAX_CONN 8

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int alive, stopReq, nconn; static double deadline;
static char tok[17];
static struct { int seq; char text[400]; } typed;
static struct { int seq; char type[16], id[64], name[200], poster[512]; } playQ; /* etapa-87: "Watch on TV" from the phone */
static unsigned hits;
static int (*simklFn)(const char *key);
static int (*anilistFn)(const char *key); /* etapa-93 */
static int (*extFn)(const char *url); /* etapa-95 */
static int (*rowsFn)(const char *q); /* etapa-104 */
static int (*restoreFn)(const char *json, size_t len); /* etapa-106 */
static char *(*duoFn)(const char *path, const char *query, const char **ctype); /* etapa-83: the Duo session */
static int (*keyFn)(const char *key), (*traktFn)(const char *key), (*mdbFn)(const char *key), (*debFn)(const char *svc, const char *key);
static int (*iptvFn)(const char *m3u, const char *epg);

/* the pages speak the app's language: its translations of these, taken when a screen asks for the server
   (the server thread never reads the dictionaries, which a language change rebuilds) */
static const char *PK[] = { "Watch on TV", "Playing on TV", "Search on TV", "Search on your TV", "What you type shows up on the TV as you type.", "Film or series", "Sent", "Can\xe2\x80\x99t reach the TV",
  "Titles and descriptions", "Titles and descriptions in your language", "Paste your TMDB API key (or API Read Access Token). Get one at", "It stays on your TV.",
  "API key", "Save", "Checking\xe2\x80\xa6", "Saved. You can close this page.", "TMDB didn\xe2\x80\x99t accept this key.",
  "Ratings and reviews", "Ratings and reviews from Trakt", "Paste your Trakt Client ID. To get one:", "open", "sign in, then Settings \xe2\x80\xba Your API Apps \xe2\x80\xba New Application. Any name; as the redirect URI paste",
  "then Save and copy the Client ID.", "Client ID", "Trakt didn\xe2\x80\x99t accept this id.", "This code has changed. Scan the code on your TV again." };
#define NPK (int)(sizeof PK / sizeof PK[0])
static struct { char lang[8]; int rtl; char *t[NPK]; } str;

static double mono(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return ts.tv_sec + ts.tv_nsec / 1e9; }
static void make_token(void) {
  if (tok[0]) return;
  const char *t = getenv("SB_PHONE_TOKEN"); /* tests only: a known token */
  if (t && strlen(t) == 16 && strspn(t, "0123456789abcdef") == 16) { snprintf(tok, sizeof tok, "%s", t); return; }
  unsigned char b[8] = { 0 }; int fd = open("/dev/urandom", O_RDONLY), ok = 0;
  if (fd >= 0) { ok = read(fd, b, 8) == 8; close(fd); }
  if (!ok) { unsigned long long x = (unsigned long long)time(NULL) ^ ((unsigned long long)getpid() << 32) ^ (unsigned long long)(mono() * 1e9); for (int i = 0; i < 8; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; b[i] = (unsigned char)x; } }
  for (int i = 0; i < 8; i++) snprintf(tok + i * 2, 3, "%02x", b[i]);
}
static void take_strings(void) {
  pthread_mutex_lock(&mu);
  snprintf(str.lang, sizeof str.lang, "%s", i18n_lang()); str.rtl = i18n_rtl();
  for (int i = 0; i < NPK; i++) { free(str.t[i]); const char *v = T(PK[i]); size_t n = strlen(v); if (n > 300 * 4) n = 300 * 4; str.t[i] = malloc(n + 1); memcpy(str.t[i], v, n); str.t[i][n] = 0; }
  pthread_mutex_unlock(&mu);
}
static const char *pt(const char *k) { for (int i = 0; i < NPK; i++) if (!strcmp(PK[i], k)) return str.t[i] && *str.t[i] ? str.t[i] : k; return k; }

/* ---- a growing text buffer ---------------------------------------------------------------------- */
typedef struct { char *p; size_t n, cap; } Buf;
static void b_put(Buf *b, const char *s, size_t n) { if (b->n + n + 1 > b->cap) { b->cap = (b->n + n + 1) * 2; b->p = realloc(b->p, b->cap); } memcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0; }
static void b_s(Buf *b, const char *s) { b_put(b, s, strlen(s)); }
static void hx(Buf *b, const char *s) { /* HTML text and attributes */
  for (; *s; s++) { switch (*s) { case '&': b_s(b, "&amp;"); break; case '<': b_s(b, "&lt;"); break; case '>': b_s(b, "&gt;"); break; case '"': b_s(b, "&quot;"); break; default: b_put(b, s, 1); } } }
static void js(Buf *b, const char *s) { /* a JavaScript string literal; "<" escaped so no text can close the script */
  b_s(b, "\"");
  for (; *s; s++) { unsigned char c = (unsigned char)*s; char e[8];
    if (c == '"' || c == '\\') { e[0] = '\\'; e[1] = (char)c; b_put(b, e, 2); }
    else if (c == '<') b_s(b, "\\u003c");
    else if (c < 0x20) { snprintf(e, sizeof e, "\\u%04x", c); b_s(b, e); }
    else b_put(b, s, 1); }
  b_s(b, "\"");
}

/* ---- the pages (as the helper served them) ----------------------------------------------------- */
static void head(Buf *b, const char *title) {
  b_s(b, "<!doctype html><html lang=\""); hx(b, str.lang); b_s(b, "\" dir=\""); b_s(b, str.rtl ? "rtl" : "ltr"); b_s(b, "\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
  /* the page in the app's accent (the colour chosen in Settings) */
  char acc[8], acc2[8], accR[24]; snprintf(acc, sizeof acc, "#%06x", (unsigned)(ACC & 0xffffff)); snprintf(acc2, sizeof acc2, "#%06x", (unsigned)(ACC2 & 0xffffff));
  snprintf(accR, sizeof accR, "%u,%u,%u", (unsigned)((ACC >> 16) & 255), (unsigned)((ACC >> 8) & 255), (unsigned)(ACC & 255));
  b_s(b, "<title>"); hx(b, title); b_s(b, "</title><style>:root{--a:"); b_s(b, acc); b_s(b, ";--a2:"); b_s(b, acc2); b_s(b, ";--ar:"); b_s(b, accR); b_s(b, "}body{margin:0;background:#0c0b11;color:#fff;font:17px -apple-system,Segoe UI,Roboto,\"Noto Sans Arabic\",Tahoma,sans-serif;display:flex;flex-direction:column;align-items:center;padding:52px 20px;text-align:center}"
    "h1{font-size:22px;margin:0 0 6px}p{margin:0 0 24px;color:#a9a3c0;max-width:520px;line-height:1.5}a{color:var(--a2)}input{width:100%;max-width:520px;box-sizing:border-box;font-size:19px;padding:16px 18px;border-radius:14px;border:2px solid var(--a);background:#16131f;color:#fff;outline:none}"
    "button{margin-top:14px;font-size:18px;font-weight:700;padding:14px 34px;border:0;border-radius:14px;background:var(--a);color:#fff}small{margin-top:14px;color:#a9a3c0}"
    /* the TV's two soft glows behind the page, slowly turning; sending, they sweep up towards the TV */
    "body{position:relative;overflow-x:hidden;min-height:100vh;box-sizing:border-box}body>*{position:relative;z-index:1}"
    ".g{position:fixed;z-index:0;width:120vmax;height:95vmax;border-radius:50%;pointer-events:none;background:radial-gradient(closest-side,rgba(var(--ar),.42),rgba(var(--ar),0));will-change:transform}"
    "#g1{left:-62vmax;top:-48vmax;animation:o1 70s linear infinite}#g2{right:-62vmax;bottom:-48vmax;opacity:.8;animation:o2 90s linear infinite}"
    "@keyframes o1{0%{transform:rotate(0) translate(6vmax,0)}100%{transform:rotate(360deg) translate(6vmax,0)}}@keyframes o2{0%{transform:rotate(0) translate(-6vmax,0)}100%{transform:rotate(-360deg) translate(-6vmax,0)}}"
    "#w{position:fixed;inset:0;z-index:0;pointer-events:none}"
    ".go #w{animation:up .7s cubic-bezier(.3,.7,.3,1)}@keyframes up{0%{transform:none;opacity:1}45%{transform:translateY(-14vh) scale(1.06);opacity:.55}100%{transform:none;opacity:1}}"
    "</style></head><body><div id=\"w\"><div class=\"g\" id=\"g1\"></div><div class=\"g\" id=\"g2\"></div></div>");
}
static void stale_page(Buf *b) { /* an old code (the app started again since), or a mistyped address: say so, not a bare error */
  head(b, pt("Search on TV")); b_s(b, "<h1>"); hx(b, pt("This code has changed. Scan the code on your TV again.")); b_s(b, "</h1></body></html>"); }
static void search_page(Buf *b) {
  head(b, pt("Search on TV")); b_s(b, "<h1>"); hx(b, pt("Search on your TV")); b_s(b, "</h1><p>"); hx(b, pt("What you type shows up on the TV as you type.")); b_s(b, "</p>");
  b_s(b, "<input id=\"q\" autofocus autocomplete=\"off\" placeholder=\""); hx(b, pt("Film or series")); b_s(b, "\"><small id=\"s\"></small><script>"
    "var q=document.getElementById(\"q\"),s=document.getElementById(\"s\"),t=null;function send(){var x=new XMLHttpRequest();x.open(\"GET\",location.pathname+\"/q?text=\"+encodeURIComponent(q.value));"
    "var d=document.body;d.classList.remove(\"go\");void d.offsetWidth;d.classList.add(\"go\");" /* the glows sweep up towards the TV */
    "x.onload=function(){s.textContent="); js(b, pt("Sent")); b_s(b, ";};x.onerror=function(){s.textContent="); js(b, pt("Can\xe2\x80\x99t reach the TV")); b_s(b, ";};x.send();}"
    "setTimeout(function(){document.body.classList.add(\"go\");},250);" /* opened: the glows sweep up once, towards the TV */
    "q.addEventListener(\"input\",function(){clearTimeout(t);t=setTimeout(send,250);clearTimeout(u);u=setTimeout(look,600);});q.addEventListener(\"keydown\",function(e){if(e.keyCode===13){clearTimeout(t);send();look();q.blur();}});"
    /* etapa-87: the results here too (Cinemeta, from the phone), each with Watch on TV */
    "var u=null,R=document.getElementById(\"r\");function look(){var v=q.value.trim();if(v.length<2){RR().innerHTML=\"\";return;}var out=[],n=0;[\"movie\",\"series\"].forEach(function(tp){var x=new XMLHttpRequest();x.open(\"GET\",\"https://v3-cinemeta.strem.io/catalog/\"+tp+\"/top/search=\"+encodeURIComponent(v)+\".json\");"
    "x.onload=function(){try{(JSON.parse(x.responseText).metas||[]).slice(0,8).forEach(function(m){m.t=tp;out.push(m);});}catch(e){}if(++n==2)show(out);};x.onerror=function(){if(++n==2)show(out);};x.send();});}"
    "function show(a){var R=RR();R.innerHTML=\"\";a.forEach(function(m){var d=document.createElement(\"div\");d.className=\"it\";var im=document.createElement(\"img\");im.src=m.poster||\"\";d.appendChild(im);var w=document.createElement(\"div\");var h=document.createElement(\"b\");h.textContent=m.name+(m.releaseInfo?\" (\"+m.releaseInfo+\")\":\"\");w.appendChild(h);"
    "var bt=document.createElement(\"button\");bt.textContent=");
  js(b, pt("Watch on TV")); b_s(b, ";bt.onclick=function(){var x=new XMLHttpRequest();x.open(\"GET\",location.pathname+\"/play?type=\"+m.t+\"&id=\"+encodeURIComponent(m.id)+\"&name=\"+encodeURIComponent(m.name||\"\")+\"&poster=\"+encodeURIComponent(m.poster||\"\"));x.onload=function(){bt.textContent=");
  js(b, pt("Playing on TV")); b_s(b, ";};x.send();};w.appendChild(bt);d.appendChild(w);R.appendChild(d);});}"
    "</script><style>.it{display:flex;gap:12px;align-items:center;margin:12px 0;text-align:left}.it img{width:64px;height:96px;object-fit:cover;border-radius:8px;background:#222}.it b{display:block;margin-bottom:8px}.it button{background:#e51a2e;color:#fff;border:0;border-radius:20px;padding:10px 16px;font-size:15px}</style><div id=\"r\"></div></body></html>");
}
static void tmdb_page(Buf *b) {
  head(b, pt("Titles and descriptions")); b_s(b, "<h1>"); hx(b, pt("Titles and descriptions in your language")); b_s(b, "</h1><p>"); hx(b, pt("Paste your TMDB API key (or API Read Access Token). Get one at"));
  b_s(b, " <a href=\"https://www.themoviedb.org/settings/api\" target=\"_blank\" rel=\"noopener\" dir=\"ltr\">themoviedb.org/settings/api</a>. "); hx(b, pt("It stays on your TV.")); b_s(b, "</p>");
  b_s(b, "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\""); hx(b, pt("API key")); b_s(b, "\"><button id=\"b\">"); hx(b, pt("Save")); b_s(b, "</button><small id=\"s\"></small><script>"
    "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent="); js(b, pt("Checking\xe2\x80\xa6")); b_s(b, ";var x=new XMLHttpRequest();"
    "x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?"); js(b, pt("Saved. You can close this page.")); b_s(b, ":"); js(b, pt("TMDB didn\xe2\x80\x99t accept this key.")); b_s(b, ";};"
    "x.onerror=function(){s.textContent="); js(b, pt("Can\xe2\x80\x99t reach the TV")); b_s(b, ";};x.send();};</script></body></html>");
}
static void mdb_page(Buf *b) {
  head(b, pt("Scores from other sites")); b_s(b, "<h1>"); hx(b, pt("Rotten Tomatoes, Metacritic and more")); b_s(b, "</h1><p>"); hx(b, pt("Paste your MDBList API key. It is free: sign in at"));
  b_s(b, " <a href=\"https://mdblist.com/preferences/\" target=\"_blank\" rel=\"noopener\" dir=\"ltr\">mdblist.com/preferences</a>, "); hx(b, pt("and copy the key at the bottom of the page.")); b_s(b, " "); hx(b, pt("It stays on your TV.")); b_s(b, "</p>");
  b_s(b, "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\""); hx(b, pt("API key")); b_s(b, "\"><button id=\"b\">"); hx(b, pt("Save")); b_s(b, "</button><small id=\"s\"></small><script>"
    "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent="); js(b, pt("Checking\xe2\x80\xa6")); b_s(b, ";var x=new XMLHttpRequest();"
    "x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?"); js(b, pt("Saved. You can close this page.")); b_s(b, ":"); js(b, pt("MDBList didn\xe2\x80\x99t accept this key.")); b_s(b, ";};"
    "x.onerror=function(){s.textContent="); js(b, pt("Can\xe2\x80\x99t reach the TV")); b_s(b, ";};x.send();};</script></body></html>");
}
static void anilist_page(Buf *b) { /* etapa-93: AniList: your app's Client ID makes the login link; the token AniList then shows comes back here */
  head(b, "AniList"); b_s(b, "<h1>AniList</h1><p>1. Em <a href=\"https://anilist.co/settings/developer\" target=\"_blank\" rel=\"noopener\">anilist.co/settings/developer</a> crie um cliente (qualquer nome) com o <b>Redirect URL</b>: <code>https://anilist.co/api/v2/oauth/pin</code> e cole aqui o <b>ID</b> dele:</p>"
    "<input id=\"c\" dir=\"ltr\" inputmode=\"numeric\" autocomplete=\"off\" placeholder=\"Client ID\"><button id=\"g\">Entrar no AniList</button>"
    "<p>2. Autorize. O AniList mostra um c\xc3\xb3" "digo grande (o token): copie e cole aqui:</p>"
    "<textarea id=\"k\" dir=\"ltr\" rows=\"4\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"Token\" style=\"width:100%;box-sizing:border-box\"></textarea><button id=\"b\">Salvar</button><small id=\"s\"></small><script>"
    "var c=document.getElementById(\"c\"),k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"g\").onclick=function(){var v=c.value.trim();if(!/^[0-9]+$/.test(v)){s.textContent=\"Client ID inv\u00e1lido\";return;}window.open(\"https://anilist.co/api/v2/oauth/authorize?client_id=\"+v+\"&response_type=token\",\"_blank\");};"
    "document.getElementById(\"b\").onclick=function(){s.textContent=\"Enviando\u2026\";var x=new XMLHttpRequest();x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?\"Pronto. Veja na TV.\":\"Token inv\u00e1lido\";};x.send();};</script></body></html>"); }
static void ext_page(Buf *b) { /* etapa-95: a Nuvio plugin repository (its manifest.json) */
  head(b, "Plugins"); b_s(b, "<h1>Plugins do Nuvio</h1><p>Cole o endere\xc3\xa7o do reposit\xc3\xb3rio (o link do <b>manifest.json</b>). A TV baixa os plugins e eles aparecem em Configura\xc3\xa7\xc3\xb5" "es \xe2\x80\xba Plugins, onde d\xc3\xa1 para ligar e desligar cada um.</p>"
    "<input id=\"k\" dir=\"ltr\" type=\"url\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"https://\xe2\x80\xa6/manifest.json\"><button id=\"b\">Adicionar</button><small id=\"s\"></small><script>"
    "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent=\"Enviando\u2026\";var x=new XMLHttpRequest();"
    "x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?\"Pronto. A TV est\u00e1 baixando os plugins.\":\"Endere\u00e7o inv\u00e1lido\";if(x.status===204)k.value=\"\";};"
    "x.onerror=function(){s.textContent=\"N\u00e3o foi poss\u00edvel acessar a TV\";};x.send();};</script></body></html>"); }
static void rows_page(Buf *b) { /* etapa-104: a Home row of your own (TMDB's Discover) */
  head(b, "Fileira"); b_s(b, "<h1>Nova fileira no In\xc3\xad" "cio</h1><p>Escolha o que entra. Deixe em branco o que n\xc3\xa3o importa.</p>"
    "<input id=\"n\" placeholder=\"Nome (ex.: Coreanos da Netflix)\" maxlength=\"60\">"
    "<select id=\"t\"><option value=\"movie\">Filmes</option><option value=\"tv\">S\xc3\xa9ries</option></select>"
    "<select id=\"g\"><option value=\"\">Qualquer g\xc3\xaanero</option><option value=\"28/10759\">A\xc3\xa7\xc3\xa3o</option><option value=\"12/10759\">Aventura</option><option value=\"16/16\">Anima\xc3\xa7\xc3\xa3o</option>"
    "<option value=\"35/35\">Com\xc3\xa9" "dia</option><option value=\"80/80\">Crime</option><option value=\"99/99\">Document\xc3\xa1rio</option><option value=\"18/18\">Drama</option><option value=\"10751/10751\">Fam\xc3\xadlia</option>"
    "<option value=\"14/10765\">Fantasia</option><option value=\"878/10765\">Fic\xc3\xa7\xc3\xa3o cient\xc3\xad" "fica</option><option value=\"27/9648\">Terror</option><option value=\"9648/9648\">Mist\xc3\xa9rio</option>"
    "<option value=\"53/80\">Suspense</option><option value=\"10749/18\">Romance</option><option value=\"10752/10768\">Guerra</option><option value=\"37/37\">Faroeste</option></select>"
    "<select id=\"p\"><option value=\"\">Qualquer servi\xc3\xa7o</option><option value=\"8\">Netflix</option><option value=\"119\">Prime Video</option><option value=\"337\">Disney+</option><option value=\"1899\">Max</option>"
    "<option value=\"350\">Apple TV+</option><option value=\"307\">Globoplay</option><option value=\"531\">Paramount+</option><option value=\"283\">Crunchyroll</option></select>"
    "<select id=\"l\"><option value=\"\">Qualquer idioma original</option><option value=\"en\">Ingl\xc3\xaas</option><option value=\"pt\">Portugu\xc3\xaas</option><option value=\"ko\">Coreano</option>"
    "<option value=\"ja\">Japon\xc3\xaas (anime)</option><option value=\"es\">Espanhol</option><option value=\"fr\">Franc\xc3\xaas</option><option value=\"hi\">Indiano</option></select>"
    "<input id=\"a\" inputmode=\"numeric\" placeholder=\"Do ano (ex.: 1990)\" maxlength=\"4\"><input id=\"z\" inputmode=\"numeric\" placeholder=\"At\xc3\xa9 o ano (ex.: 1999)\" maxlength=\"4\">"
    "<select id=\"r\"><option value=\"\">Qualquer nota</option><option value=\"6\">Nota 6+</option><option value=\"7\">Nota 7+</option><option value=\"8\">Nota 8+</option></select>"
    "<select id=\"s\"><option value=\"popularity.desc\">Mais populares</option><option value=\"vote_average.desc\">Mais bem avaliados</option><option value=\"primary_release_date.desc\">Mais novos</option></select>"
    "<button id=\"b\">Criar fileira</button><small id=\"x\"></small><script>"
    "function v(i){return document.getElementById(i).value.trim();}var x=document.getElementById(\"x\");document.getElementById(\"b\").onclick=function(){"
    "if(!v(\"n\")){x.textContent=\"Dê um nome\";return;}var t=v(\"t\"),g=v(\"g\"),s=v(\"s\");if(g)g=g.split(\"/\")[t==\"tv\"?1:0];if(t==\"tv\"&&s==\"primary_release_date.desc\")s=\"first_air_date.desc\";"
    "var q=\"n=\"+encodeURIComponent(v(\"n\"))+\"&t=\"+t+\"&g=\"+g+\"&p=\"+v(\"p\")+\"&l=\"+v(\"l\")+\"&a=\"+v(\"a\")+\"&b=\"+v(\"z\")+\"&r=\"+v(\"r\")+\"&s=\"+s;"
    "x.textContent=\"Enviando…\";var r=new XMLHttpRequest();r.open(\"GET\",location.pathname+\"/set?\"+q);r.onload=function(){x.textContent=r.status===204?\"Pronto! Veja no Início da TV. Pode criar outra.\":\"Não deu (máximo 8 fileiras)\";};"
    "r.onerror=function(){x.textContent=\"Não foi possível acessar a TV\";};r.send();};</script></body></html>"); }
static void backup_page(Buf *b) { /* etapa-106: the app's settings, lists and keys: saved to the phone, or brought back */
  head(b, "Backup"); b_s(b, "<h1>Backup do Lumen</h1><p>Guarda tudo: configura\xc3\xa7\xc3\xb5" "es, perfis, listas, fileiras, plugins e as chaves. Guarde o arquivo em lugar seguro (ele tem as suas chaves).</p>"
    "<a href=\"backup/file\" download><button>Baixar o backup</button></a><h1 style=\"margin-top:28px\">Restaurar</h1><p>Escolha um arquivo de backup do Lumen. A TV troca tudo pelo que est\xc3\xa1 nele e fecha o app: \xc3\xa9 s\xc3\xb3 abrir de novo.</p>"
    "<input id=\"f\" type=\"file\" accept=\".json,application/json\"><button id=\"r\">Restaurar na TV</button><small id=\"x\"></small><script>"
    "var x=document.getElementById(\"x\");document.getElementById(\"r\").onclick=function(){var f=document.getElementById(\"f\").files[0];if(!f){x.textContent=\"Escolha o arquivo\";return;}"
    "x.textContent=\"Enviando…\";var r=new XMLHttpRequest();r.open(\"POST\",location.pathname+\"/restore\");r.onload=function(){x.textContent=r.status===204?\"Restaurado! Abra o Lumen de novo na TV.\":\"Esse arquivo não é um backup do Lumen\";};"
    "r.onerror=function(){x.textContent=\"Não foi possível acessar a TV\";};r.send(f);};</script></body></html>"); }
static void simkl_page(Buf *b) { /* Simkl: the Client ID of the user's own Simkl app */
  head(b, "Simkl"); b_s(b, "<h1>Simkl</h1><p>Em <a href=\"https://simkl.com/settings/developer/\" target=\"_blank\" rel=\"noopener\">simkl.com/settings/developer</a> crie um app (qualquer nome; redirect: urn:ietf:wg:oauth:2.0:oob) e cole o <b>Client ID</b>. Depois a TV mostra um c\xc3\xb3" "digo para digitar em simkl.com/pin.</p>"
    "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"Client ID\"><button id=\"b\">Salvar</button><small id=\"s\"></small><script>"
    "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent=\"Enviando\u2026\";var x=new XMLHttpRequest();"
    "x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?\"Pronto. Veja o c\u00f3digo na TV.\":\"Client ID inv\u00e1lido\";};"
    "x.onerror=function(){s.textContent=\"N\u00e3o foi poss\u00edvel acessar a TV\";};x.send();};</script></body></html>");
}
static void deb_page(Buf *b) { /* debrid: the service and its key */
  head(b, "Debrid"); b_s(b, "<h1>TorBox, Real-Debrid, Premiumize</h1><p>Escolha o servi\xc3\xa7o e cole a sua chave de API. "
    "TorBox: <a href=\"https://torbox.app/settings\" target=\"_blank\" rel=\"noopener\">torbox.app/settings</a> \xc2\xb7 Real-Debrid: <a href=\"https://real-debrid.com/apitoken\" target=\"_blank\" rel=\"noopener\">real-debrid.com/apitoken</a> \xc2\xb7 "
    "Premiumize: <a href=\"https://www.premiumize.me/account\" target=\"_blank\" rel=\"noopener\">premiumize.me/account</a>. Ela fica s\xc3\xb3 na sua TV.</p>"
    "<select id=\"v\" style=\"font-size:18px;padding:12px;border-radius:12px;margin-bottom:12px;width:100%\"><option value=\"torbox\">TorBox</option><option value=\"realdebrid\">Real-Debrid</option><option value=\"premiumize\">Premiumize</option></select>"
    "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"Chave de API\"><button id=\"b\">Salvar</button><small id=\"s\"></small><script>"
    "var k=document.getElementById(\"k\"),v=document.getElementById(\"v\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent=\"Verificando\u2026\";var x=new XMLHttpRequest();"
    "x.open(\"GET\",location.pathname+\"/set?svc=\"+v.value+\"&key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?\"Salvo. Pode fechar esta p\u00e1gina.\":\"O servi\u00e7o n\u00e3o aceitou esta chave.\";};"
    "x.onerror=function(){s.textContent=\"N\u00e3o foi poss\u00edvel acessar a TV\";};x.send();};</script></body></html>");
}
static void trakt_page(Buf *b) {
  head(b, pt("Ratings and reviews")); b_s(b, "<h1>"); hx(b, pt("Ratings and reviews from Trakt")); b_s(b, "</h1><p>"); hx(b, pt("Paste your Trakt Client ID. To get one:")); b_s(b, " "); hx(b, pt("open"));
  b_s(b, " <a href=\"https://trakt.tv/oauth/applications/new\" target=\"_blank\" rel=\"noopener\" dir=\"ltr\">trakt.tv/oauth/applications</a>, "); hx(b, pt("sign in, then Settings \xe2\x80\xba Your API Apps \xe2\x80\xba New Application. Any name; as the redirect URI paste"));
  b_s(b, " <code dir=\"ltr\">urn:ietf:wg:oauth:2.0:oob</code>, "); hx(b, pt("then Save and copy the Client ID.")); b_s(b, " "); hx(b, pt("It stays on your TV.")); b_s(b, "</p>");
  b_s(b, "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\""); hx(b, pt("Client ID")); b_s(b, "\"><button id=\"b\">"); hx(b, pt("Save")); b_s(b, "</button><small id=\"s\"></small><script>"
    "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent="); js(b, pt("Checking\xe2\x80\xa6")); b_s(b, ";var x=new XMLHttpRequest();"
    "x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?"); js(b, pt("Saved. You can close this page.")); b_s(b, ":"); js(b, pt("Trakt didn\xe2\x80\x99t accept this id.")); b_s(b, ";};"
    "x.onerror=function(){s.textContent="); js(b, pt("Can\xe2\x80\x99t reach the TV")); b_s(b, ";};x.send();};</script></body></html>");
}

/* ---- requests ------------------------------------------------------------------------------------ */
static void sendall(int fd, const char *p, size_t n) { while (n) { ssize_t w = send(fd, p, n, MSG_NOSIGNAL); if (w <= 0) { if (w < 0 && errno == EINTR) continue; return; } p += w; n -= (size_t)w; } }
static void reply(int fd, int code, const char *extra, const char *body, size_t blen) {
  const char *st = code == 200 ? "OK" : code == 204 ? "No Content" : code == 302 ? "Found" : code == 400 ? "Bad Request" : code == 404 ? "Not Found" : "Error";
  char h[1024]; int n = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\n%s%sContent-Length: %zu\r\nConnection: close\r\n\r\n", code, st, code == 404 ? "" : "Cache-Control: no-store\r\n", extra ? extra : "", body ? blen : 0);
  sendall(fd, h, (size_t)n); if (body && blen) sendall(fd, body, blen);
}
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
/* one query parameter, decoded as a form value ('+' is a space); "" when absent */
static void qparam(const char *q, const char *name, char *out, size_t cap) {
  size_t nl = strlen(name), o = 0; out[0] = 0;
  while (q && *q) {
    const char *amp = strchr(q, '&'), *end = amp ? amp : q + strlen(q);
    if ((size_t)(end - q) > nl && !strncmp(q, name, nl) && q[nl] == '=') {
      for (const char *s = q + nl + 1; s < end && o + 1 < cap; s++) {
        if (*s == '+') out[o++] = ' ';
        else if (*s == '%' && s + 2 < end && hexv(s[1]) >= 0 && hexv(s[2]) >= 0) { out[o++] = (char)(hexv(s[1]) * 16 + hexv(s[2])); s += 2; }
        else out[o++] = *s; }
      out[o] = 0; return; }
    q = amp ? amp + 1 : NULL; }
}
/* what the phone typed, as the helper kept it: 80 characters at most, control characters and <> as spaces,
   broken UTF-8 dropped */
static void clean_text(const char *in, char *out, size_t cap) {
  size_t o = 0; int units = 0; const unsigned char *s = (const unsigned char *)in;
  while (*s && units < 80) {
    unsigned c = *s; int n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0, ok = n > 0;
    for (int i = 1; ok && i < n; i++) if ((s[i] & 0xc0) != 0x80) ok = 0;
    if (!ok) { s++; continue; }
    if (o + n + 1 > cap) break;
    if (n == 1 && (c < 0x20 || c == '<' || c == '>')) out[o++] = ' '; else { memcpy(out + o, s, n); o += n; }
    units += n == 4 ? 2 : 1; s += n; }
  out[o] = 0;
}
static const char *pl(const char *en, const char *ptb) { return !strncmp(str.lang, "pt", 2) ? ptb : en; } /* (this page is worded here: English, and Portuguese for a Portuguese app) */
static void iptv_page(Buf *b) {
  head(b, "IPTV"); b_s(b, "<h1>"); hx(b, pl("Your IPTV list", "Sua lista IPTV")); b_s(b, "</h1><p>"); hx(b, pl("Paste the list link (M3U) and, if you have one, the guide link (EPG). Both stay on your TV only.", "Cole o link da lista (M3U) e, se tiver, o link do guia (EPG). Os dois ficam s\xc3\xb3 na sua TV.")); b_s(b, "</p>");
  b_s(b, "<input id=\"m\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\""); hx(b, pl("List link (M3U)", "Link da lista (M3U)")); b_s(b, "\">");
  b_s(b, "<input id=\"e\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\""); hx(b, pl("Guide link (EPG, optional)", "Link do guia (EPG, opcional)")); b_s(b, "\"><button id=\"b\">"); hx(b, pt("Save")); b_s(b, "</button><small id=\"s\"></small><script>"
    "var m=document.getElementById(\"m\"),e=document.getElementById(\"e\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent="); js(b, pt("Checking\xe2\x80\xa6")); b_s(b, ";var x=new XMLHttpRequest();"
    "x.open(\"GET\",location.pathname+\"/set?m3u=\"+encodeURIComponent(m.value.trim())+\"&epg=\"+encodeURIComponent(e.value.trim()));x.onload=function(){s.textContent=x.status===204?"); js(b, pt("Saved. You can close this page.")); b_s(b, ":"); js(b, pl("That does not look like a link.", "Isso n\xc3\xa3o parece um link.")); b_s(b, ";};"
    "x.onerror=function(){s.textContent="); js(b, pt("Can\xe2\x80\x99t reach the TV")); b_s(b, ";};x.send();};</script></body></html>");
}

static void handle(int fd) {
  char req[MAX_REQ + 1]; size_t got = 0;
  while (got < MAX_REQ) { ssize_t r = recv(fd, req + got, MAX_REQ - got, 0); if (r <= 0) break; got += (size_t)r; req[got] = 0; if (strstr(req, "\r\n\r\n") || strstr(req, "\n\n")) break; }
  req[got] = 0;
  char *sp1 = strchr(req, ' '), *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
  /* etapa-106: the backup: the app's state as a file (GET), and one sent back to restore (POST, its body read here) */
  if (sp1 && sp2 && !strncmp(sp1 + 1, "/t/", 3) && sp2 - sp1 > 19 && !strncmp(sp1 + 4, tok, 16)) {
    char tg[64]; snprintf(tg, sizeof tg, "%.*s", (int)(sp2 - (sp1 + 21)), sp1 + 21);
    if (!strncmp(req, "GET ", 4) && !strcmp(tg, "backup/file")) { char pth[600]; snprintf(pth, sizeof pth, "%s/state.json", store_data_dir()); FILE *f = fopen(pth, "rb"); if (!f) { reply(fd, 404, NULL, NULL, 0); return; }
      fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); char *b = n > 0 && n < (16l << 20) ? malloc((size_t)n) : NULL; size_t rd = b ? fread(b, 1, (size_t)n, f) : 0; fclose(f);
      if (!b) { reply(fd, 500, NULL, NULL, 0); return; } char dn[96]; time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
      snprintf(dn, sizeof dn, "Content-Type: application/json\r\nContent-Disposition: attachment; filename=\"lumen-backup-%04d-%02d-%02d.json\"\r\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
      reply(fd, 200, dn, b, rd); free(b); return; }
    if (!strncmp(req, "POST ", 5) && !strcmp(tg, "backup/restore")) { const char *cl = strcasestr(req, "content-length:"); long len = cl ? atol(cl + 15) : 0; char *hend = strstr(req, "\r\n\r\n");
      if (!hend || len <= 0 || len > (16l << 20)) { reply(fd, 400, NULL, NULL, 0); return; }
      char *body = malloc((size_t)len + 1); if (!body) { reply(fd, 500, NULL, NULL, 0); return; } size_t have = got - (size_t)(hend + 4 - req); if (have > (size_t)len) have = (size_t)len; memcpy(body, hend + 4, have);
      while (have < (size_t)len) { ssize_t r = recv(fd, body + have, (size_t)len - have, 0); if (r <= 0) break; have += (size_t)r; } body[have] = 0;
      pthread_mutex_lock(&mu); int (*fn)(const char *, size_t) = restoreFn; pthread_mutex_unlock(&mu);
      int ok = have == (size_t)len && fn && fn(body, have); free(body); reply(fd, ok ? 204 : 400, NULL, NULL, 0); return; } }
  if (!sp1 || !sp2 || strncmp(req, "GET ", 4)) { reply(fd, 404, NULL, NULL, 0); return; }
  *sp2 = 0; char *target = sp1 + 1, *q = strchr(target, '?'); if (q) *q++ = 0;
  /* /t/<token>, then nothing, /q, /tmdb, /tmdb/set, /trakt or /trakt/set */
  const char *rest = NULL;
  if (!strncmp(target, "/t/", 3) && strlen(target) >= 19 && !strncmp(target + 3, tok, 16)) {
    rest = target + 19;
    if (*rest && strcmp(rest, "/q") && strcmp(rest, "/play") && strcmp(rest, "/tmdb") && strcmp(rest, "/tmdb/set") && strcmp(rest, "/trakt") && strcmp(rest, "/trakt/set") && strcmp(rest, "/mdb") && strcmp(rest, "/mdb/set") && strcmp(rest, "/deb") && strcmp(rest, "/deb/set") && strcmp(rest, "/simkl") && strcmp(rest, "/simkl/set") && strcmp(rest, "/anilist") && strcmp(rest, "/anilist/set") && strcmp(rest, "/ext") && strcmp(rest, "/ext/set") && strcmp(rest, "/rows") && strcmp(rest, "/rows/set") && strcmp(rest, "/backup") && strcmp(rest, "/iptv") && strcmp(rest, "/iptv/set")) rest = NULL; }
  if (!rest && !strncmp(target, "/t/", 3) && strlen(target) >= 23 && !strncmp(target + 3, tok, 16) && !strncmp(target + 19, "/duo", 4)) { /* etapa-83: the Duo session's page and its calls */
    pthread_mutex_lock(&mu); char *(*fn)(const char *, const char *, const char **) = duoFn; if (!strcmp(target + 19, "/duo")) hits++; pthread_mutex_unlock(&mu);
    const char *ct = "application/json"; char *body = fn ? fn(target + 19, q ? q : "", &ct) : NULL;
    if (!body) { reply(fd, 204, NULL, NULL, 0); return; } char hd[96]; snprintf(hd, sizeof hd, "Content-Type: %s; charset=utf-8\r\nCache-Control: no-store\r\n", ct); reply(fd, 200, hd, body, strlen(body)); free(body); return; }
  if (!rest) { if (!strncmp(target, "/t/", 3) || !strcmp(target, "/")) { Buf b = { 0 }; pthread_mutex_lock(&mu); stale_page(&b); pthread_mutex_unlock(&mu); reply(fd, 404, "Content-Type: text/html; charset=utf-8\r\n", b.p, b.n); free(b.p); } else reply(fd, 404, NULL, NULL, 0); return; }
  if (strcmp(rest, "/q") && strcmp(rest, "/play") && strcmp(rest, "/tmdb/set") && strcmp(rest, "/trakt/set") && strcmp(rest, "/mdb/set") && strcmp(rest, "/deb/set") && strcmp(rest, "/simkl/set") && strcmp(rest, "/anilist/set") && strcmp(rest, "/ext/set") && strcmp(rest, "/rows/set") && strcmp(rest, "/iptv/set")) { pthread_mutex_lock(&mu); hits++; pthread_mutex_unlock(&mu); } /* a code was opened */
  if (!strcmp(rest, "/iptv/set")) {
    char m[2048], e[2048]; qparam(q, "m3u", m, sizeof m); qparam(q, "epg", e, sizeof e);
    pthread_mutex_lock(&mu); int (*fn)(const char *, const char *) = iptvFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(m, e) ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/deb/set")) {
    char sv[32], key[1024]; qparam(q, "svc", sv, sizeof sv); qparam(q, "key", key, sizeof key);
    pthread_mutex_lock(&mu); int (*fn)(const char *, const char *) = debFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(sv, key) ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/rows/set")) { /* etapa-104 */
    pthread_mutex_lock(&mu); int (*fn)(const char *) = rowsFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(q ? q : "") ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/ext/set")) { /* etapa-95 */
    char key[800]; qparam(q, "key", key, sizeof key);
    pthread_mutex_lock(&mu); int (*fn)(const char *) = extFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(key) ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/anilist/set")) { /* etapa-93 */
    char key[1600]; qparam(q, "key", key, sizeof key);
    pthread_mutex_lock(&mu); int (*fn)(const char *) = anilistFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(key) ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/simkl/set")) {
    char key[1024]; qparam(q, "key", key, sizeof key);
    pthread_mutex_lock(&mu); int (*fn)(const char *) = simklFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(key) ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/mdb/set")) {
    char key[1024]; qparam(q, "key", key, sizeof key);
    pthread_mutex_lock(&mu); int (*fn)(const char *) = mdbFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(key) ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/tmdb/set") || !strcmp(rest, "/trakt/set")) {
    char key[1024]; qparam(q, "key", key, sizeof key);
    pthread_mutex_lock(&mu); int (*fn)(const char *) = rest[1] == 't' && rest[2] == 'm' ? keyFn : traktFn; pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(key) ? 204 : 400, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/play")) { /* etapa-87: Watch on TV */
    pthread_mutex_lock(&mu); playQ.seq++; qparam(q, "type", playQ.type, sizeof playQ.type); qparam(q, "id", playQ.id, sizeof playQ.id); qparam(q, "name", playQ.name, sizeof playQ.name); qparam(q, "poster", playQ.poster, sizeof playQ.poster); pthread_mutex_unlock(&mu);
    reply(fd, 204, NULL, NULL, 0); return; }
  if (!strcmp(rest, "/q")) {
    char raw[1024], t[400]; qparam(q, "text", raw, sizeof raw); clean_text(raw, t, sizeof t);
    pthread_mutex_lock(&mu); typed.seq++; snprintf(typed.text, sizeof typed.text, "%s", t); pthread_mutex_unlock(&mu);
    reply(fd, 204, NULL, NULL, 0); return; }
  Buf b = { 0 };
  pthread_mutex_lock(&mu); if (!strcmp(rest, "/tmdb")) tmdb_page(&b); else if (!strcmp(rest, "/trakt")) trakt_page(&b); else if (!strcmp(rest, "/mdb")) mdb_page(&b); else if (!strcmp(rest, "/deb")) deb_page(&b); else if (!strcmp(rest, "/simkl")) simkl_page(&b); else if (!strcmp(rest, "/anilist")) anilist_page(&b); else if (!strcmp(rest, "/ext")) ext_page(&b); else if (!strcmp(rest, "/rows")) rows_page(&b); else if (!strcmp(rest, "/backup")) backup_page(&b); else if (!strcmp(rest, "/iptv")) iptv_page(&b); else search_page(&b); pthread_mutex_unlock(&mu);
  reply(fd, 200, "Content-Type: text/html; charset=utf-8\r\n", b.p, b.n); free(b.p);
}
static void *conn_main(void *arg) {
  int fd = (int)(size_t)arg;
  handle(fd); shutdown(fd, SHUT_WR); close(fd);
  pthread_mutex_lock(&mu); nconn--; pthread_mutex_unlock(&mu);
  return NULL;
}
static void sock_opts(int fd) {
  struct timeval tv = { 5, 0 }; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv); /* a phone that stops talking frees its thread */
#ifdef SO_NOSIGPIPE
  int one = 1; setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}
static int port = HTTPD_PORT; /* the one it listens on: the first free from HTTPD_PORT (another app can hold it) */
static int listen_one(int pn);
static int listen_on(void) { for (int i = 0; i < 20; i++) { int fd = listen_one(HTTPD_PORT + i); if (fd >= 0) { if (port != HTTPD_PORT + i) fprintf(stderr, "[httpd] port %d busy: on %d\n", HTTPD_PORT, HTTPD_PORT + i); port = HTTPD_PORT + i; return fd; } } return -1; }
static int listen_one(int pn) {
  int fd = socket(AF_INET, SOCK_STREAM, 0); if (fd < 0) return -1;
  int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); fcntl(fd, F_SETFD, FD_CLOEXEC);
  struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)pn); a.sin_addr.s_addr = htonl(INADDR_ANY);
#ifdef SB_MAC
  if (!getenv("SB_PHONE_LAN")) a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* the preview: this machine only (an open port made macOS ask for network access at every new build); SB_PHONE_LAN=1 opens it to the phone */
#endif
  if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8)) { close(fd); return -1; }
  return fd;
}
static void *srv_main(void *arg) {
  int lfd = (int)(size_t)arg;
  for (;;) {
    pthread_mutex_lock(&mu);
    if (stopReq || mono() > deadline) { close(lfd); alive = 0; pthread_mutex_unlock(&mu); return NULL; } /* closed before it says so: a new start can bind again */
    pthread_mutex_unlock(&mu);
    struct pollfd p = { lfd, POLLIN, 0 }; /* woken every half second to see whether it should go */
    if (poll(&p, 1, 500) <= 0 || !(p.revents & POLLIN)) continue;
    int c = accept(lfd, NULL, NULL); if (c < 0) continue;
    fcntl(c, F_SETFD, FD_CLOEXEC); sock_opts(c);
    pthread_mutex_lock(&mu); int busy = nconn >= MAX_CONN; if (!busy) nconn++; pthread_mutex_unlock(&mu);
    if (busy) { close(c); continue; }
    pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&at, 128 * 1024);
    if (pthread_create(&t, &at, conn_main, (void *)(size_t)c)) { close(c); pthread_mutex_lock(&mu); nconn--; pthread_mutex_unlock(&mu); }
    pthread_attr_destroy(&at);
  }
}

/* ---- the main thread's side ---------------------------------------------------------------------- */
int httpd_start(void) {
  make_token(); take_strings();
  pthread_mutex_lock(&mu);
  deadline = mono() + IDLE_SEC; stopReq = 0;
  if (alive) { pthread_mutex_unlock(&mu); return 1; } /* on already (or still closing: it stays) */
  pthread_mutex_unlock(&mu);
  int fd = listen_on(); if (fd < 0) { fprintf(stderr, "[httpd] ports %d-%d: %s\n", HTTPD_PORT, HTTPD_PORT + 19, strerror(errno)); return 0; }
  pthread_mutex_lock(&mu); alive = 1; pthread_mutex_unlock(&mu);
  pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&at, 128 * 1024);
  int bad = pthread_create(&t, &at, srv_main, (void *)(size_t)fd); pthread_attr_destroy(&at);
  if (bad) { close(fd); pthread_mutex_lock(&mu); alive = 0; pthread_mutex_unlock(&mu); return 0; }
  return 1;
}
/* the TV's address on its network: the one its own traffic leaves by (a datagram socket "connected" outward sends
   nothing and says which address the route takes), else the first IPv4 address that is up and running and not the
   loopback, a self-assigned 169.254 one or Wi-Fi Direct's 192.168.49 (a side interface many TVs keep up) */
static int lan_ip(char *out, size_t cap) {
  out[0] = 0;
  { int s = socket(AF_INET, SOCK_DGRAM, 0); if (s >= 0) { struct sockaddr_in d; memset(&d, 0, sizeof d); d.sin_family = AF_INET; d.sin_port = htons(53); inet_pton(AF_INET, "8.8.8.8", &d.sin_addr);
      struct sockaddr_in me; socklen_t ml = sizeof me; if (!connect(s, (struct sockaddr *)&d, sizeof d) && !getsockname(s, (struct sockaddr *)&me, &ml)) { unsigned h = ntohl(me.sin_addr.s_addr);
        if (h && (h >> 24) != 127 && (h >> 16) != 0xa9fe) inet_ntop(AF_INET, &me.sin_addr, out, (socklen_t)cap); } close(s); } }
  if (out[0]) return 1;
  struct ifaddrs *ifs = NULL, *i; if (getifaddrs(&ifs)) return 0;
  for (i = ifs; i && !out[0]; i = i->ifa_next) {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_RUNNING)) continue;
    struct in_addr a = ((struct sockaddr_in *)i->ifa_addr)->sin_addr; unsigned h = ntohl(a.s_addr);
    if ((h >> 16) == 0xa9fe || (h >> 8) == 0xc0a831 || h == 0) continue;
    inet_ntop(AF_INET, &a, out, (socklen_t)cap); }
  freeifaddrs(ifs); return out[0] != 0;
}
int httpd_url(const char *suffix, char *out, size_t cap) {
  char ip[64]; out[0] = 0;
  if (!httpd_start() || !lan_ip(ip, sizeof ip)) return 0;
  snprintf(out, cap, "http://%s:%d/t/%s%s", ip, port, tok, suffix ? suffix : ""); return 1;
}
void httpd_url_shown(const char *url, char *out, size_t cap) {
  const char *t = strstr(url, "/t/"); if (!t) { snprintf(out, cap, "%s", url); return; }
  const char *e = t + 3; while ((*e >= '0' && *e <= '9') || (*e >= 'a' && *e <= 'f')) e++;
  snprintf(out, cap, "%.*s/t/\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2%s", (int)(t - url), url, e);
}
int httpd_play_take(int since, char *type, char *id, char *name, char *poster) { /* etapa-87 */
  pthread_mutex_lock(&mu); int s = playQ.seq; if (s > since) { snprintf(type, 16, "%s", playQ.type); snprintf(id, 64, "%s", playQ.id); snprintf(name, 200, "%s", playQ.name); snprintf(poster, 512, "%s", playQ.poster); } pthread_mutex_unlock(&mu); return s; }
int httpd_typed(int since, char *out, size_t cap) {
  pthread_mutex_lock(&mu); int s = typed.seq; if (s > since && out && cap) snprintf(out, cap, "%s", typed.text); pthread_mutex_unlock(&mu); return s;
}
unsigned httpd_hits(void) { pthread_mutex_lock(&mu); unsigned h = hits; pthread_mutex_unlock(&mu); return h; }
void httpd_set_key_handler(int (*fn)(const char *key)) { pthread_mutex_lock(&mu); keyFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_iptv_handler(int (*fn)(const char *m3u, const char *epg)) { pthread_mutex_lock(&mu); iptvFn = fn; pthread_mutex_unlock(&mu); }
int httpd_qparam(const char *q, const char *name, char *out, size_t cap) { out[0] = 0; qparam(q, name, out, cap); return out[0] != 0; }
void httpd_set_duo_handler(char *(*fn)(const char *, const char *, const char **)) { pthread_mutex_lock(&mu); duoFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_restore_handler(int (*fn)(const char *, size_t)) { pthread_mutex_lock(&mu); restoreFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_rows_handler(int (*fn)(const char *)) { pthread_mutex_lock(&mu); rowsFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_ext_handler(int (*fn)(const char *)) { pthread_mutex_lock(&mu); extFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_anilist_handler(int (*fn)(const char *)) { pthread_mutex_lock(&mu); anilistFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_simkl_handler(int (*fn)(const char *)) { pthread_mutex_lock(&mu); simklFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_deb_handler(int (*fn)(const char *, const char *)) { pthread_mutex_lock(&mu); debFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_mdb_handler(int (*fn)(const char *key)) { pthread_mutex_lock(&mu); mdbFn = fn; pthread_mutex_unlock(&mu); }
void httpd_set_trakt_handler(int (*fn)(const char *key)) { pthread_mutex_lock(&mu); traktFn = fn; pthread_mutex_unlock(&mu); }
