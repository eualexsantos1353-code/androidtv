#!/data/data/com.termux/files/usr/bin/bash
# HomeDesk no celular velho: bash homedesk.sh instalar | baixar | senha | ligar | parar
set -u
R="${HD_RAIZ:-https://raw.githubusercontent.com/eualexsantos1353-code/androidtv/main}"
D="$HOME/homedesk"; C="$HOME/.homedesk"; mkdir -p "$D" "$C"; chmod 700 "$C"
PORTA="${HD_PORTA:-8899}"

baixar() { # so troca os arquivos se todos vierem inteiros
  local n="$C/novo" f; rm -rf "$n"; mkdir -p "$n"
  for f in servidor.js app.js tela.html manifest.json icone.png homedesk.sh; do curl -fsSL -m 60 -o "$n/$f" "$R/homedesk/$f" || { echo "Nao consegui baixar. Confere o Wi-Fi."; return 1; }; done
  curl -fsSL -m 60 -o "$n/ponte" "$R/ponte/ponte.sh" || { echo "Nao consegui baixar a ponte."; return 1; }
  node --check "$n/servidor.js" 2>/dev/null && node --check "$n/app.js" 2>/dev/null && bash -n "$n/homedesk.sh" && bash -n "$n/ponte" && grep -q '^VERSAO=' "$n/ponte" || { echo "O arquivo veio com defeito. Nao mudei nada."; return 1; }
  if ! cmp -s "$n/ponte" "$HOME/ponte.sh"; then
    if [ -f "$HOME/ponte.sh" ]; then cp "$HOME/ponte.sh" "$C/ponte.antiga"; bash "$HOME/ponte.sh" parar >/dev/null; fi
    mv "$n/ponte" "$HOME/ponte.sh"; [ -f "$HOME/.ponte-lumen/conf" ] && { nohup bash "$HOME/ponte.sh" ligar >> "$HOME/ponte.log" 2>&1 & }
  fi
  rm -f "$n/ponte"
  if [ -s "$D/servidor.js" ] && ! cmp -s "$n/servidor.js" "$D/servidor.js"; then rm -rf "$C/antes"; mkdir -p "$C/antes"; cp "$D"/* "$C/antes"/; grep -oE "VERSAO = '[0-9.]+'" "$n/servidor.js" | head -1 | grep -oE '[0-9.]+' > "$C/prova"; fi
  mv "$n"/* "$D"/; rm -rf "$n"; echo "HomeDesk na versao mais nova."; }
vivo() { local p; p=$(cat "$C/laco" 2>/dev/null) && [ -n "$p" ] && [ "$p" != $$ ] && kill -0 "$p" 2>/dev/null && grep -qa homedesk.sh "/proc/$p/cmdline" 2>/dev/null; }
parar() { if vivo; then kill "$(cat "$C/laco")" 2>/dev/null; fi; local p; p=$(cat "$C/pid" 2>/dev/null); [ -n "$p" ] && grep -qa servidor.js "/proc/$p/cmdline" 2>/dev/null && kill "$p"; rm -f "$C/laco" "$C/pid"; }
ligar() { # se o servidor cair, volta sozinho
  if vivo; then echo "O HomeDesk ja esta ligado."; return; fi; echo $$ > "$C/laco"; command -v termux-wake-lock >/dev/null && termux-wake-lock
  # versao nova que cai duas vezes antes de completar 1 minuto: volta a de antes
  local c caiu=0; export HD_LACO=2; while true; do [ -f "$HOME/homedesk.log" ] && tail -n 200 "$HOME/homedesk.log" > "$C/log" && cat "$C/log" > "$HOME/homedesk.log"
    node "$D/servidor.js" >> "$HOME/homedesk.log" 2>&1; c=$?; [ $c = 3 ] && return
    if [ $c != 0 ] && [ -s "$C/prova" ] && [ -s "$C/antes/servidor.js" ]; then caiu=$((caiu+1)); if [ $caiu -ge 2 ]; then cp "$C/prova" "$C/ruim"; cp "$C/prova" "$C/voltou"; rm -f "$C/prova"; cp "$C/antes"/* "$D"/; caiu=0; echo "Versao nova nao ligou, voltei a de antes" >> "$HOME/homedesk.log"; fi; else caiu=0; fi
    sleep 4; done; }
solta() { local s=; command -v setsid >/dev/null && s=setsid # (sem isso o node cai junto quando a sessao do Termux fecha)
  nohup $s bash "$D/homedesk.sh" ligar > /dev/null 2>&1 < /dev/null & }
instalar() {
  echo "1 de 4: instalando os programas (uns minutos)..."; export DEBIAN_FRONTEND=noninteractive
  if ! command -v node >/dev/null || ! command -v termux-battery-status >/dev/null; then { apt-get update; command -v node >/dev/null || apt-get install -y -o Dpkg::Options::=--force-confnew nodejs-lts; apt-get install -y -o Dpkg::Options::=--force-confnew termux-api; } < /dev/null > "$HOME/instalar.log" 2>&1; fi
  for p in node curl adb jq; do command -v $p >/dev/null || { echo "Faltou instalar: $p. Manda um print disso pro Claude."; exit 1; }; done
  echo "2 de 4: baixando o HomeDesk..."; baixar || exit 1
  echo "3 de 4: senha"; if [ -s "$C/conf.json" ] && grep -q '"dono"' "$C/conf.json"; then echo "Ja tem senha. Para trocar: bash homedesk/homedesk.sh senha"; else node "$D/servidor.js" senha < /dev/tty || exit 1; fi
  echo "4 de 4: ligando..."; mkdir -p "$HOME/.termux/boot"
  printf '#!/data/data/com.termux/files/usr/bin/sh\ntermux-wake-lock\nexec bash "$HOME/homedesk/homedesk.sh" ligar\n' > "$HOME/.termux/boot/homedesk"; chmod 700 "$HOME/.termux/boot/homedesk"
  parar; solta
  local i ip ok=; for i in 1 2 3 4 5 6 7 8 9 10; do sleep 1; curl -fs -m 2 -o /dev/null "http://127.0.0.1:$PORTA/" && { ok=1; break; }; done
  [ -n "$ok" ] || { echo "Nao ligou. Manda um print disso:"; tail -n 5 "$HOME/homedesk.log"; exit 1; }
  ip=$(ifconfig 2>/dev/null | grep -A1 '^wlan0' | grep -oE 'inet [0-9.]+' | cut -d' ' -f2)
  echo; echo "PRONTO. No seu celular, no mesmo Wi-Fi, abre no Chrome:"; echo; echo "   http://${ip:-IP-DO-MOTO}:$PORTA"; echo; }
case "${1:-instalar}" in instalar) instalar ;; baixar) baixar ;; senha) node "$D/servidor.js" senha && { parar; solta; } ;; ligar) ligar ;; reinicia) parar; sleep 1; solta ;; parar) parar; echo "HomeDesk parado." ;; *) echo "Use: instalar, baixar, senha, ligar ou parar" ;; esac
