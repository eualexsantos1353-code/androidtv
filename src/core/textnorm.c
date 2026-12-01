#include "core/textnorm.h"
#include <string.h>

static int small_cap(unsigned cp) { /* small capitals and the superscript capitals: their letter, else 0 */
  static const struct { unsigned cp; char c; } T[] = { {0x1D00,'a'},{0x0299,'b'},{0x1D04,'c'},{0x1D05,'d'},{0x1D07,'e'},{0xA730,'f'},{0x0262,'g'},{0x029C,'h'},{0x026A,'i'},{0x1D0A,'j'},{0x1D0B,'k'},{0x029F,'l'},{0x1D0D,'m'},{0x0274,'n'},{0x1D0F,'o'},{0x1D18,'p'},{0x01EB,'q'},{0x0280,'r'},{0xA731,'s'},{0x1D1B,'t'},{0x1D1C,'u'},{0x1D20,'v'},{0x1D21,'w'},{0x028F,'y'},{0x1D22,'z'},
    {0x1D2C,'a'},{0x1D2E,'b'},{0x1D30,'d'},{0x1D31,'e'},{0x1D33,'g'},{0x1D34,'h'},{0x1D35,'i'},{0x1D36,'j'},{0x1D37,'k'},{0x1D38,'l'},{0x1D39,'m'},{0x1D3A,'n'},{0x1D3C,'o'},{0x1D3E,'p'},{0x1D3F,'r'},{0x1D40,'t'},{0x1D41,'u'},{0x1D42,'w'},
    {0x00B2,'2'},{0x00B3,'3'},{0x00B9,'1'},{0x2070,'0'},{0x2074,'4'},{0x2075,'5'},{0x2076,'6'},{0x2077,'7'},{0x2078,'8'},{0x2079,'9'},{0x2080,'0'},{0x2081,'1'},{0x2082,'2'},{0x2083,'3'},{0x2084,'4'},{0x2085,'5'},{0x2086,'6'},{0x2087,'7'},{0x2088,'8'},{0x2089,'9'} };
  for (size_t i = 0; i < sizeof T / sizeof *T; i++) if (T[i].cp == cp) return T[i].c; return 0; }
static int plain_of(unsigned cp) {
  if (cp >= 0x1D400 && cp <= 0x1D6A3) { int i = (int)((cp - 0x1D400) % 52); return i < 26 ? 'a' + i : 'a' + i - 26; } /* bold, italic, script, fraktur, double-struck, sans, mono */
  if (cp >= 0x1D7CE && cp <= 0x1D7FF) return '0' + (int)((cp - 0x1D7CE) % 10);
  if (cp >= 0xFF01 && cp <= 0xFF5E) { int c = (int)(cp - 0xFEE0); return c >= 'A' && c <= 'Z' ? c + 32 : c; } /* fullwidth */
  if (cp >= 0x24B6 && cp <= 0x24CF) return 'a' + (int)(cp - 0x24B6); if (cp >= 0x24D0 && cp <= 0x24E9) return 'a' + (int)(cp - 0x24D0); /* circled */
  if (cp >= 0x1F130 && cp <= 0x1F149) return 'a' + (int)(cp - 0x1F130); if (cp >= 0x1F150 && cp <= 0x1F169) return 'a' + (int)(cp - 0x1F150); if (cp >= 0x1F170 && cp <= 0x1F189) return 'a' + (int)(cp - 0x1F170); /* squared, negative */
  return small_cap(cp); }
void sb_plain_lower(const char *in, char *out, size_t cap) {
  size_t o = 0; const unsigned char *s = (const unsigned char *)in; if (!cap) return;
  while (*s && o + 1 < cap) {
    unsigned c = *s; int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1; unsigned cp = n == 1 ? c : n == 2 ? c & 31 : n == 3 ? c & 15 : c & 7;
    int ok = 1; for (int k = 1; k < n; k++) { if ((s[k] & 0xC0) != 0x80) { ok = 0; break; } cp = (cp << 6) | (s[k] & 63); }
    if (!ok) n = 1, cp = c;
    if (n == 1) { out[o++] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c); s++; continue; }
    int p = plain_of(cp);
    if (p) out[o++] = (char)p;
    else { if (o + (size_t)n >= cap) break; memcpy(out + o, s, (size_t)n); o += (size_t)n; }
    s += n; }
  out[o] = 0; }
